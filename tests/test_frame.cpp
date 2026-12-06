#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "openiris/frame.hpp"
#include "openiris/queue.hpp"
#include "openiris/video_source.hpp"  // bgr_to_gray(), bgr_to_yuv420()

using namespace oi;

TEST_CASE("frames return to the pool when the last reference goes") {
  FramePool pool(2, 8, 4);
  REQUIRE(pool.available() == 2);
  {
    FrameRef a = pool.acquire();
    REQUIRE(a);
    REQUIRE(pool.available() == 1);
    FrameRef b = a;  // a second user of the same frame
    REQUIRE(a.use_count() == 2);
    a.reset();
    REQUIRE(pool.available() == 1);  // b still holds it
    REQUIRE(b.use_count() == 1);
  }
  REQUIRE(pool.available() == 2);
}

TEST_CASE("an exhausted pool gives an empty reference") {
  FramePool pool(1, 4, 4);
  FrameRef a = pool.acquire();
  FrameRef b = pool.acquire();
  REQUIRE(a);
  REQUIRE_FALSE(b);
}

TEST_CASE("frames resize within capacity and keep their info") {
  FramePool pool(1, 10, 10);
  FrameRef f = pool.acquire();
  f.writable()->resize(5, 4);
  REQUIRE(f->width() == 5);
  REQUIRE(f->stride() == 5);
  f.writable()->mutable_row(3)[4] = 77;
  REQUIRE(f->at(4, 3) == 77);
  f.writable()->mutable_info().frame_number = 42;
  REQUIRE(f->info().frame_number == 42);
  REQUIRE_THROWS(f.writable()->resize(11, 10));
}

TEST_CASE("moving a reference doesn't change the count") {
  FramePool pool(1, 4, 4);
  FrameRef a = pool.acquire();
  FrameRef b = std::move(a);
  REQUIRE_FALSE(a);
  REQUIRE(b.use_count() == 1);
}

TEST_CASE("queues and rings give frames back when items leave, and keep a fixed size") {
  FramePool pool(4, 4, 4);
  {
    BoundedQueue<FrameRef> q(2);
    REQUIRE(q.try_push(pool.acquire()));
    REQUIRE(q.try_push(pool.acquire()));
    REQUIRE_FALSE(q.try_push(pool.acquire()));  // full: refused (and that frame went back)
    REQUIRE(pool.available() == 2);
    auto a = q.pop();
    REQUIRE(a);
    a.reset();
    REQUIRE(pool.available() == 3);  // the popped slot doesn't hold on to the frame
    REQUIRE(q.try_push(pool.acquire()));  // wraps around
    q.clear();
    REQUIRE(pool.available() == 4);
  }
  {
    Ring<FrameRef> r(2);
    r.push_back(pool.acquire());
    r.push_back(pool.acquire());
    r.push_back(pool.acquire());  // overwrites the oldest, giving it back
    REQUIRE(r.size() == 2);
    REQUIRE(pool.available() == 2);
    r.pop_front();
    REQUIRE(pool.available() == 3);
    r.clear();
    REQUIRE(pool.available() == 4);
  }
  Ring<int> r(3);
  for (int i = 0; i < 10; ++i) r.push_back(i);
  REQUIRE(r.size() == 3);
  REQUIRE(r.front() == 7);
  REQUIRE(r[1] == 8);
  REQUIRE(r.back() == 9);
}

TEST_CASE("the live mailbox keeps the newest values, oldest first, and drops the oldest when full") {
  Mailbox<int> box(3);
  CHECK_FALSE(box.put(1));
  CHECK_FALSE(box.put(2));
  CHECK_FALSE(box.put(3));
  CHECK(box.put(4));  // full: 1 goes
  CHECK(box.put(5));  // and 2
  CHECK(box.take() == 3);
  CHECK_FALSE(box.put(6));  // room again
  CHECK(box.try_take() == 4);
  CHECK(box.try_take() == 5);
  CHECK(box.try_take() == 6);
  CHECK_FALSE(box.try_take());
  CHECK_FALSE(box.put(7));  // empty again, nothing was left behind
  CHECK(box.take(0.001) == 7);
}

TEST_CASE("a mailbox of one is one slot: a newer value replaces the one waiting") {
  Mailbox<int> box;  // the default
  CHECK_FALSE(box.put(1));
  CHECK(box.put(2));
  CHECK(box.put(3));
  CHECK(box.try_take() == 3);
  CHECK_FALSE(box.try_take());
}

TEST_CASE("a mailbox waits for a value, wakes the reader that spins and the one that sleeps, and ends at close") {
  for (const double spin : {0.0, 0.05}) {
    Mailbox<int> box(2);
    std::optional<int> got;
    std::thread reader([&] { got = box.take(spin); });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK_FALSE(box.put(9));
    reader.join();
    CHECK(got == 9);
    std::optional<int> after = 1;
    std::thread closed([&] { after = box.take(spin); });
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    box.close();
    closed.join();
    CHECK_FALSE(after);
  }
}

TEST_CASE("a mailbox gives its frames back when it drops the oldest or is closed") {
  FramePool pool(4, 4, 4);
  Mailbox<FrameRef> box(2);
  CHECK_FALSE(box.put(pool.acquire()));
  CHECK_FALSE(box.put(pool.acquire()));
  CHECK(pool.available() == 2);
  CHECK(box.put(pool.acquire()));  // the oldest goes: its frame is back
  CHECK(pool.available() == 2);
  auto oldest = box.try_take();
  REQUIRE(oldest);
  oldest.reset();
  CHECK(pool.available() == 3);  // the taken slot doesn't hold on to the frame
  box.close();
  CHECK(pool.available() == 4);
}

TEST_CASE("a pool's format sets what its frames hold: color takes 1.5 bytes a pixel") {
  REQUIRE(frame_bytes(5, 3, PixelFormat::Gray8) == 15);
  REQUIRE(frame_bytes(5, 3, PixelFormat::Yuv420) == 15 + 2 * (3 * 2));  // color planes 3 x 2
  REQUIRE(std::string(to_string(PixelFormat::Yuv420)) == "yuv420");

  FramePool gray(1, 6, 4);
  REQUIRE(gray.format() == PixelFormat::Gray8);
  FrameRef g = gray.acquire();
  REQUIRE_THROWS_AS(g.writable()->resize(6, 4, PixelFormat::Yuv420), std::invalid_argument);
  REQUIRE_FALSE(g->color());

  FramePool color(1, 6, 4, PixelFormat::Yuv420);
  FrameRef c = color.acquire();
  c.writable()->resize(5, 3, PixelFormat::Yuv420);
  REQUIRE(c->color());
  REQUIRE(c->chroma_width() == 3);
  REQUIRE(c->chroma_height() == 2);
  // Back in the pool and out again, a frame is gray until its source fills it in color.
  c.reset();
  c = color.acquire();
  REQUIRE_FALSE(c->color());
}

TEST_CASE("a color frame's luminance is the gray conversion's, and rgb() gives back its colors") {
  // 5 x 3, odd both ways: the last column and row of color blocks are partial. One color (BGR) per
  // 2 x 2 block.
  const std::array<std::array<int, 3>, 6> colors{{{0, 0, 255}, {0, 255, 0}, {255, 0, 0},  // red, green, blue
                                                   {0, 255, 255}, {255, 255, 255}, {60, 110, 190}}};
  auto color_at = [&](int x, int y) { return colors[static_cast<std::size_t>((y / 2) * 3 + x / 2)]; };
  std::vector<std::uint8_t> bgr(5 * 3 * 3);
  for (int y = 0; y < 3; ++y) {
    for (int x = 0; x < 5; ++x) {
      for (int k = 0; k < 3; ++k) bgr[static_cast<std::size_t>((y * 5 + x) * 3 + k)] = static_cast<std::uint8_t>(color_at(x, y)[static_cast<std::size_t>(k)]);
    }
  }
  FramePool pool(1, 5, 3, PixelFormat::Yuv420);
  FrameRef f = pool.acquire();
  bgr_to_yuv420(bgr.data(), 5, 3, 15, 3, *f.writable());
  REQUIRE(f->format() == PixelFormat::Yuv420);
  REQUIRE(f->width() == 5);

  std::vector<std::uint8_t> gray(15);
  bgr_to_gray(bgr.data(), 5, 3, 15, 3, gray.data(), 5);
  for (int y = 0; y < 3; ++y) {
    for (int x = 0; x < 5; ++x) REQUIRE(f->at(x, y) == gray[static_cast<std::size_t>(y * 5 + x)]);
  }
  // Pure red: U 85, V 255 (full-range BT.601).
  REQUIRE(f->u_row(0)[0] == 85);
  REQUIRE(f->v_row(0)[0] == 255);

  std::array<std::uint8_t, 15 * 3> rgb{};
  f->rgb(Rect{0, 0, 5, 3}, rgb.data(), 15);
  for (int y = 0; y < 3; ++y) {
    for (int x = 0; x < 5; ++x) {
      for (int k = 0; k < 3; ++k) {
        const int got = rgb[static_cast<std::size_t>((y * 5 + x) * 3 + k)];
        REQUIRE(std::abs(got - color_at(x, y)[static_cast<std::size_t>(2 - k)]) <= 2);  // RGB from BGR
      }
    }
  }
  // A region starts at its own top-left.
  std::array<std::uint8_t, 2 * 2 * 3> part{};
  f->rgb(Rect{3, 1, 2, 2}, part.data(), 6);
  for (int k = 0; k < 3; ++k) REQUIRE(part[static_cast<std::size_t>(k)] == rgb[static_cast<std::size_t>((1 * 5 + 3) * 3 + k)]);
  REQUIRE_THROWS_AS(f->rgb(Rect{4, 0, 2, 1}, part.data(), 6), std::invalid_argument);

  // A gray frame gives its luminance in all three.
  FrameRef g = pool.acquire();
  REQUIRE_FALSE(g);  // the pool's only frame is in use
  f.reset();
  g = pool.acquire();
  g.writable()->resize(5, 3);
  for (int y = 0; y < 3; ++y) std::memcpy(g.writable()->mutable_row(y), gray.data() + y * 5, 5);
  g->rgb(Rect{0, 0, 5, 3}, rgb.data(), 15);
  for (std::size_t i = 0; i < 15; ++i) {
    REQUIRE(rgb[3 * i] == gray[i]);
    REQUIRE(rgb[3 * i + 1] == gray[i]);
    REQUIRE(rgb[3 * i + 2] == gray[i]);
  }
}

TEST_CASE("a frame turned by a camera's mounting: pixels, size, color and the ROI go with it") {
  // 4 × 2 gray, then 4 × 2 yuv420: the pixel at (x, y) is 10 y + x.
  FramePool pool(1, 4, 2);
  FrameRef f = pool.acquire();
  Frame& fr = *f.writable();
  for (int y = 0; y < 2; ++y) {
    for (int x = 0; x < 4; ++x) fr.mutable_row(y)[x] = static_cast<std::uint8_t>(10 * y + x);
  }
  fr.mutable_info().roi = Rect{1, 0, 2, 2};
  fr.correct(90, false, 4, 2);  // clockwise: the top row becomes the right column
  REQUIRE(fr.width() == 2);
  REQUIRE(fr.height() == 4);
  CHECK(fr.at(1, 0) == 0);   // the old top left corner is the new top right
  CHECK(fr.at(0, 0) == 10);  // the old bottom left, the new top left
  CHECK(fr.at(1, 3) == 3);   // the old top right, the new bottom right
  CHECK(fr.info().roi == Rect{0, 1, 2, 2});
  fr.correct(270, false, 2, 4);  // back
  REQUIRE(fr.width() == 4);
  CHECK(fr.at(3, 1) == 13);
  CHECK(fr.info().roi == Rect{1, 0, 2, 2});
  fr.correct(180, false, 4, 2);
  CHECK(fr.at(0, 0) == 13);
  CHECK(fr.info().roi == Rect{1, 0, 2, 2});

  FramePool color(1, 4, 2, PixelFormat::Yuv420);
  FrameRef g = color.acquire();
  Frame& cf = *g.writable();
  cf.resize(4, 2, PixelFormat::Yuv420);
  for (int y = 0; y < 2; ++y) {
    for (int x = 0; x < 4; ++x) cf.mutable_row(y)[x] = 100;
  }
  cf.mutable_u_row(0)[0] = 1;  // chroma 2 × 1: u = (1, 2), v = (3, 4)
  cf.mutable_u_row(0)[1] = 2;
  cf.mutable_v_row(0)[0] = 3;
  cf.mutable_v_row(0)[1] = 4;
  cf.correct(90, false, 4, 2);
  REQUIRE(cf.chroma_width() == 1);
  REQUIRE(cf.chroma_height() == 2);
  CHECK(cf.u_row(0)[0] == 1);
  CHECK(cf.u_row(1)[0] == 2);
  CHECK(cf.v_row(1)[0] == 4);
}

TEST_CASE("a frame is flipped left to right, after the turn, in the same pass (CameraRig::mirror)") {
  FramePool pool(1, 4, 2);
  FrameRef f = pool.acquire();
  Frame& fr = *f.writable();
  for (int y = 0; y < 2; ++y) {
    for (int x = 0; x < 4; ++x) fr.mutable_row(y)[x] = static_cast<std::uint8_t>(10 * y + x);
  }
  fr.mutable_info().roi = Rect{0, 0, 1, 2};
  fr.correct(0, true, 4, 2);
  CHECK(fr.info().mirrored);
  CHECK(fr.at(0, 0) == 3);
  CHECK(fr.at(3, 1) == 10);
  CHECK(fr.info().roi == Rect{3, 0, 1, 2});
  fr.correct(0, true, 4, 2);  // flipped back
  CHECK(fr.at(0, 0) == 0);
  CHECK(fr.info().roi == Rect{0, 0, 1, 2});
  // Turned a quarter, then flipped: the top row (0 1 2 3) is the right column, top to bottom, and the flip puts it on the left.
  fr.correct(90, true, 4, 2);
  REQUIRE(fr.width() == 2);
  CHECK(fr.at(0, 0) == 0);
  CHECK(fr.at(0, 3) == 3);
  CHECK(fr.at(1, 0) == 10);
  CHECK(fr.info().roi == Rect{0, 0, 2, 1});  // the roi's column 0 is the top row once turned; the flip keeps a full-width roi where it was
}
