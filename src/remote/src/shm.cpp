#include "openiris/shm.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"

namespace oi {

namespace {

constexpr char kMagic[8] = {'O', 'I', 'S', 'H', 'M', '0', '0', '1'};

std::atomic_ref<std::uint64_t> write_count(ShmHeader* h) { return std::atomic_ref<std::uint64_t>(h->write_count); }

// Records are copied as 64-bit words with relaxed atomic operations: the reader may copy a slot
// while the writer overwrites it (it then discards the copy), and plain memcpy would make that a
// data race in C++'s terms.
constexpr std::size_t kWords = sizeof(ShmRecord) / sizeof(std::uint64_t);
static_assert(sizeof(ShmRecord) % sizeof(std::uint64_t) == 0, "records are whole 64-bit words");

void store_record(ShmRecord* slot, const ShmRecord& r) {
  std::uint64_t words[kWords];
  std::memcpy(words, &r, sizeof r);
  auto* dst = reinterpret_cast<std::uint64_t*>(slot);
  for (std::size_t w = 0; w < kWords; ++w) std::atomic_ref<std::uint64_t>(dst[w]).store(words[w], std::memory_order_relaxed);
}

void load_record(const ShmRecord* slot, ShmRecord& out) {
  std::uint64_t words[kWords];
  auto* src = const_cast<std::uint64_t*>(reinterpret_cast<const std::uint64_t*>(slot));
  for (std::size_t w = 0; w < kWords; ++w) words[w] = std::atomic_ref<std::uint64_t>(src[w]).load(std::memory_order_relaxed);
  std::memcpy(&out, words, sizeof out);
}

// A mapping of a named shared-memory object.
class Mapping {
 public:
  Mapping(const std::string& name, std::size_t size, bool create) : size_(size) {
#if defined(_WIN32)
    const std::string n = name;
    if (create) {
      handle_ = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(size), n.c_str());
    } else {
      handle_ = OpenFileMappingA(FILE_MAP_READ, FALSE, n.c_str());
    }
    if (!handle_) throw std::runtime_error("shared memory " + name + ": can't " + (create ? "create" : "open"));
    data_ = MapViewOfFile(handle_, create ? FILE_MAP_ALL_ACCESS : FILE_MAP_READ, 0, 0, create ? size : 0);
    if (!data_) {
      CloseHandle(handle_);
      throw std::runtime_error("shared memory " + name + ": can't map");
    }
    if (!create) {
      MEMORY_BASIC_INFORMATION info{};
      VirtualQuery(data_, &info, sizeof info);
      size_ = info.RegionSize;
    }
#else
    name_ = "/" + name;
    const int fd = create ? shm_open(name_.c_str(), O_CREAT | O_RDWR, 0644) : shm_open(name_.c_str(), O_RDONLY, 0);
    if (fd < 0) throw std::runtime_error("shared memory " + name + ": can't " + (create ? "create" : "open"));
    if (create && ftruncate(fd, static_cast<off_t>(size)) != 0) {
      close(fd);
      throw std::runtime_error("shared memory " + name + ": can't size");
    }
    if (!create) {
      // The size comes from the header.
      ShmHeader h{};
      void* p = mmap(nullptr, sizeof h, PROT_READ, MAP_SHARED, fd, 0);
      if (p == MAP_FAILED) {
        close(fd);
        throw std::runtime_error("shared memory " + name + ": can't map");
      }
      std::memcpy(&h, p, sizeof h);
      munmap(p, sizeof h);
      size_ = sizeof(ShmHeader) + static_cast<std::size_t>(h.capacity) * h.record_size;
    }
    data_ = mmap(nullptr, size_, create ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (data_ == MAP_FAILED) {
      data_ = nullptr;
      throw std::runtime_error("shared memory " + name + ": can't map");
    }
    owner_ = create;
#endif
  }

  ~Mapping() {
#if defined(_WIN32)
    if (data_) UnmapViewOfFile(data_);
    if (handle_) CloseHandle(handle_);
#else
    if (data_) munmap(data_, size_);
    if (owner_) shm_unlink(name_.c_str());
#endif
  }

  [[nodiscard]] void* data() const { return data_; }
  [[nodiscard]] std::size_t size() const { return size_; }

 private:
  std::size_t size_;
  void* data_ = nullptr;
#if defined(_WIN32)
  HANDLE handle_ = nullptr;
#else
  std::string name_;
  bool owner_ = false;
#endif
};

}  // namespace

class ShmWriter::Impl {
 public:
  Impl(Tracker& tracker, std::string name, std::uint32_t capacity)
      : tracker_(tracker), name_(std::move(name)),
        mapping_(name_, sizeof(ShmHeader) + static_cast<std::size_t>(capacity) * sizeof(ShmRecord), true) {
    auto* h = static_cast<ShmHeader*>(mapping_.data());
    std::memset(h, 0, sizeof *h);
    std::memcpy(h->magic, kMagic, 8);
    h->version = 1;
    h->record_size = sizeof(ShmRecord);
    h->capacity = capacity;
#if defined(_WIN32)
    h->writer_pid = GetCurrentProcessId();
#else
    h->writer_pid = static_cast<std::uint64_t>(getpid());
#endif
    h->clock_origin = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() - now();
    header_ = h;
    records_ = reinterpret_cast<ShmRecord*>(static_cast<char*>(mapping_.data()) + sizeof(ShmHeader));
    listener_ = tracker_.on_sample([this](const Sample& s) { write(s); });
  }

  ~Impl() { tracker_.remove_sample_listener(listener_); }

  [[nodiscard]] const std::string& name() const { return name_; }

 private:
  // The live thread: a copy of about 80 bytes and one atomic store.
  void write(const Sample& s) {
    const std::uint64_t i = write_count(header_).load(std::memory_order_relaxed);
    ShmRecord r{};
    r.frame_number = s.frame_number;
    r.source_position = s.source_position;
    r.hw_timestamp = s.hw_timestamp;
    r.host_time = s.times.arrival;
    r.latency = s.times.latency();
    for (int e = 0; e < 2; ++e) {
      const EyeResult& er = s.eyes[static_cast<std::size_t>(e)];
      ShmEye& out = r.eyes[e];
      out.tracked = er.tracked ? 1 : 0;
      out.status = static_cast<std::uint8_t>(er.pupil.status);
      out.x = static_cast<float>(er.pupil.cx);
      out.y = static_cast<float>(er.pupil.cy);
      out.diameter = static_cast<float>(er.pupil.diameter);
      out.quality = static_cast<float>(er.pupil.quality);
    }
    store_record(&records_[i % header_->capacity], r);
    write_count(header_).store(i + 1, std::memory_order_release);
  }

  Tracker& tracker_;
  std::string name_;
  Mapping mapping_;
  ShmHeader* header_ = nullptr;
  ShmRecord* records_ = nullptr;
  int listener_ = 0;
};

ShmWriter::ShmWriter(Tracker& tracker, const std::string& name, std::uint32_t capacity)
    : impl_(std::make_unique<Impl>(tracker, name, capacity)) {}
ShmWriter::~ShmWriter() = default;
const std::string& ShmWriter::name() const { return impl_->name(); }

class ShmReader::Impl {
 public:
  explicit Impl(const std::string& name) : mapping_(name, 0, false) {
    header_ = static_cast<ShmHeader*>(mapping_.data());
    if (std::memcmp(header_->magic, kMagic, 8) != 0 || header_->record_size != sizeof(ShmRecord)) {
      throw std::runtime_error("shared memory " + name + " isn't an OpenIris 2 sample channel");
    }
    records_ = reinterpret_cast<const ShmRecord*>(static_cast<const char*>(mapping_.data()) + sizeof(ShmHeader));
  }
  [[nodiscard]] std::uint64_t count() const { return write_count(header_).load(std::memory_order_acquire); }
  bool get(std::uint64_t i, ShmRecord& out) const {
    const std::uint32_t cap = header_->capacity;
    for (int attempt = 0; attempt < 8; ++attempt) {
      const std::uint64_t before = count();
      // Not yet written, or overwritten. The writer starts overwriting slot i % cap (with record
      // i + cap) while the count still reads i + cap, so a count of i + cap already means "gone".
      if (i >= before || before - i >= cap) return false;
      load_record(&records_[i % cap], out);
      std::atomic_thread_fence(std::memory_order_acquire);
      const std::uint64_t after = count();
      if (after - i < cap) return true;  // the writer didn't start on this slot while we copied it
    }
    return false;
  }
  bool latest(ShmRecord& out) const {
    for (int attempt = 0; attempt < 8; ++attempt) {
      const std::uint64_t n = count();
      if (n == 0) return false;
      if (get(n - 1, out)) return true;
    }
    return false;
  }

 private:
  Mapping mapping_;
  ShmHeader* header_ = nullptr;
  const ShmRecord* records_ = nullptr;
};

ShmReader::ShmReader(const std::string& name) : impl_(std::make_unique<Impl>(name)) {}
ShmReader::~ShmReader() = default;
std::uint64_t ShmReader::count() const { return impl_->count(); }
bool ShmReader::latest(ShmRecord& out) const { return impl_->latest(out); }
bool ShmReader::get(std::uint64_t i, ShmRecord& out) const { return impl_->get(i, out); }

}  // namespace oi
