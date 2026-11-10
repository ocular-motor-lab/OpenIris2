#include <catch2/catch_test_macros.hpp>

#include "openiris/frame.hpp"
#include "openiris/queue.hpp"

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
