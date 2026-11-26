#include "openiris/shm.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>
#include <stdexcept>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <climits>
#include <csignal>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"

namespace oi {

namespace {

constexpr char kMagic[8] = {'O', 'I', 'S', 'H', 'M', '0', '0', '2'};

std::atomic_ref<std::uint64_t> atomic64(std::uint64_t& v) { return std::atomic_ref<std::uint64_t>(v); }
std::atomic_ref<std::uint64_t> write_count(ShmHeader* h) { return atomic64(h->write_count); }
std::atomic_ref<std::uint64_t> generation(ShmHeader* h) { return atomic64(h->generation); }
std::atomic_ref<std::uint32_t> field_count(ShmHeader* h) { return std::atomic_ref<std::uint32_t>(h->field_count); }

/// The size of a channel with this header.
std::size_t channel_size(const ShmHeader& h) {
  return sizeof(ShmHeader) + std::size_t{h.max_fields} * kShmNameSize +
         std::size_t{h.capacity} * h.max_fields * sizeof(double);
}

// Values are copied as 64-bit words with relaxed atomic operations: the reader may copy a slot
// while the writer overwrites it (it then discards the copy), and plain memcpy would make that a
// data race in C++'s terms.
void store_values(std::uint64_t* slot, const double* values, std::size_t n) {
  for (std::size_t w = 0; w < n; ++w) {
    std::uint64_t bits;
    std::memcpy(&bits, &values[w], sizeof bits);
    std::atomic_ref<std::uint64_t>(slot[w]).store(bits, std::memory_order_relaxed);
  }
}
void load_values(const std::uint64_t* slot, double* values, std::size_t n) {
  auto* src = const_cast<std::uint64_t*>(slot);
  for (std::size_t w = 0; w < n; ++w) {
    const std::uint64_t bits = std::atomic_ref<std::uint64_t>(src[w]).load(std::memory_order_relaxed);
    std::memcpy(&values[w], &bits, sizeof bits);
  }
}

#if !defined(_WIN32)
/// The process writing to an existing object, if it's an OpenIris 2 channel whose writer is still
/// running; 0 for anything else (left over by a writer that died, or not ours).
std::uint64_t live_writer(const std::string& path) {
  const int fd = shm_open(path.c_str(), O_RDONLY, 0);
  if (fd < 0) return 0;
  ShmHeader h{};
  struct stat st {};
  bool read = false;
  if (fstat(fd, &st) == 0 && st.st_size >= static_cast<off_t>(sizeof h)) {
    void* p = mmap(nullptr, sizeof h, PROT_READ, MAP_SHARED, fd, 0);
    if (p != MAP_FAILED) {
      std::memcpy(&h, p, sizeof h);
      munmap(p, sizeof h);
      read = true;
    }
  }
  close(fd);
  if (!read || std::memcmp(h.magic, kMagic, 8) != 0) return 0;
  // 0 or a pid beyond pid_t would make kill() signal a process group.
  if (h.writer_pid == 0 || h.writer_pid > static_cast<std::uint64_t>(INT_MAX)) return 0;
  const bool alive = kill(static_cast<pid_t>(h.writer_pid), 0) == 0 || errno == EPERM;
  return alive ? h.writer_pid : 0;
}

/// Creates the object, new. One with this name may be left over from a tracker that crashed (it
/// never unlinked it): macOS can't resize an existing object, and reusing it would also hand
/// readers a channel whose fields and ring change under them. So a leftover is unlinked and a new
/// object created: readers still attached to the old one keep a valid mapping, frozen; readers
/// that attach from now on get the new one, as after any restart. A channel whose writer is
/// still running (another tracker, or another writer in this process) is left alone.
int create_new(const std::string& path, const std::string& name) {
  for (int attempt = 0; attempt < 2; ++attempt) {
    const int fd = shm_open(path.c_str(), O_CREAT | O_EXCL | O_RDWR, 0644);
    if (fd >= 0) return fd;
    if (errno != EEXIST || attempt > 0) break;
    if (const std::uint64_t pid = live_writer(path)) {
      throw std::runtime_error("shared memory " + name + ": in use by process " + std::to_string(pid) +
                               " (another OpenIris 2?)");
    }
    shm_unlink(path.c_str());
  }
  throw std::runtime_error("shared memory " + name + ": can't create (" + std::strerror(errno) + ")");
}
#endif

// A mapping of a named shared-memory object.
class Mapping {
 public:
  Mapping(const std::string& name, std::size_t size, bool create) : size_(size) {
#if defined(_WIN32)
    const std::string n = name;
    if (create) {
      handle_ = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(size), n.c_str());
      // Windows removes a mapping with its last handle, so nothing is left over from a crash: one
      // that exists belongs to a running writer. Sharing it would mix two trackers' samples.
      if (handle_ && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(handle_);
        throw std::runtime_error("shared memory " + name + ": in use (another OpenIris 2?)");
      }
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
    const int fd = create ? create_new(name_, name) : shm_open(name_.c_str(), O_RDONLY, 0);
    if (fd < 0) throw std::runtime_error("shared memory " + name + ": can't open");
    if (create && ftruncate(fd, static_cast<off_t>(size)) != 0) {
      close(fd);
      shm_unlink(name_.c_str());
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
      size_ = channel_size(h);
    }
    data_ = mmap(nullptr, size_, create ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (data_ == MAP_FAILED) {
      data_ = nullptr;
      if (create) shm_unlink(name_.c_str());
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
  Impl(Tracker& tracker, std::string name, std::uint32_t capacity, std::vector<std::string> outputs)
      : tracker_(tracker), name_(std::move(name)), outputs_(std::move(outputs)),
        mapping_(name_, channel_size(ShmHeader{{}, 2, 0, capacity, kShmMaxFields, 0, 0, 0, 0, 0}), true) {
    auto* h = static_cast<ShmHeader*>(mapping_.data());
    std::memset(h, 0, sizeof *h);
    std::memcpy(h->magic, kMagic, 8);
    h->version = 2;
    h->capacity = capacity;
    h->max_fields = kShmMaxFields;
#if defined(_WIN32)
    h->writer_pid = GetCurrentProcessId();
#else
    h->writer_pid = static_cast<std::uint64_t>(getpid());
#endif
    h->clock_origin = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() - now();
    header_ = h;
    names_ = static_cast<char*>(mapping_.data()) + sizeof(ShmHeader);
    records_ = reinterpret_cast<std::uint64_t*>(names_ + std::size_t{kShmMaxFields} * kShmNameSize);
    listener_ = tracker_.on_sample([this](const SampleRef& s) { write(*s); });
  }

  ~Impl() { tracker_.remove_sample_listener(listener_); }

  [[nodiscard]] const std::string& name() const { return name_; }

 private:
  // The live thread. Once per run (a new layout), the fields; then per sample a row of numbers and
  // one atomic store: no allocation.
  void write(const SampleBlock& s) {
    if (layout_ != s.layout_ptr()) set_fields(s);
    const std::uint64_t i = write_count(header_).load(std::memory_order_relaxed);
    table_->numbers(s, values_.data());
    store_values(&records_[(i % header_->capacity) * kShmMaxFields], values_.data(),
                 field_count(header_).load(std::memory_order_relaxed));
    write_count(header_).store(i + 1, std::memory_order_release);
  }

  void set_fields(const SampleBlock& s) {
    layout_ = s.layout_ptr();
    table_.emplace(s.layout(), outputs_, tracker_.settings().to_json());
    values_.assign(table_->columns().size(), kNaN);
    const std::uint64_t g = generation(header_).load(std::memory_order_relaxed);
    generation(header_).store(g | 1, std::memory_order_release);  // odd: being rewritten
    const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(table_->columns().size(), kShmMaxFields));
    for (std::uint32_t f = 0; f < n; ++f) {
      char* name = names_ + std::size_t{f} * kShmNameSize;
      std::memset(name, 0, kShmNameSize);
      const std::string& column = table_->columns()[f].name;
      std::memcpy(name, column.data(), std::min(column.size(), kShmNameSize - 1));
    }
    field_count(header_).store(n, std::memory_order_relaxed);
    atomic64(header_->generation_start).store(write_count(header_).load(std::memory_order_relaxed), std::memory_order_relaxed);
    generation(header_).store((g | 1) + 1, std::memory_order_release);  // even again: in use
  }

  Tracker& tracker_;
  std::string name_;
  std::vector<std::string> outputs_;
  Mapping mapping_;
  ShmHeader* header_ = nullptr;
  char* names_ = nullptr;
  std::uint64_t* records_ = nullptr;
  SampleLayoutPtr layout_;
  std::optional<SampleTable> table_;
  std::vector<double> values_;
  int listener_ = 0;
};

ShmWriter::ShmWriter(Tracker& tracker, const std::string& name, std::uint32_t capacity, std::vector<std::string> outputs)
    : impl_(std::make_unique<Impl>(tracker, name, capacity, std::move(outputs))) {}
ShmWriter::~ShmWriter() = default;
const std::string& ShmWriter::name() const { return impl_->name(); }

class ShmReader::Impl {
 public:
  explicit Impl(const std::string& name) : mapping_(name, 0, false) {
    header_ = static_cast<ShmHeader*>(mapping_.data());
    if (std::memcmp(header_->magic, kMagic, 8) != 0 || header_->version != 2) {
      throw std::runtime_error("shared memory " + name + " isn't an OpenIris 2 sample channel (version 2)");
    }
    names_ = static_cast<const char*>(mapping_.data()) + sizeof(ShmHeader);
    records_ = reinterpret_cast<const std::uint64_t*>(names_ + std::size_t{header_->max_fields} * kShmNameSize);
  }

  [[nodiscard]] std::uint64_t count() const { return write_count(header_).load(std::memory_order_acquire); }

  [[nodiscard]] std::vector<std::string> fields() const {
    for (int attempt = 0; attempt < 1000; ++attempt) {
      const std::uint64_t g = generation(header_).load(std::memory_order_acquire);
      if (g & 1) continue;  // being rewritten
      std::vector<std::string> out;
      const std::uint32_t n = std::min(field_count(header_).load(std::memory_order_relaxed), header_->max_fields);
      for (std::uint32_t f = 0; f < n; ++f) {
        const char* name = names_ + std::size_t{f} * kShmNameSize;
        out.emplace_back(name, strnlen(name, kShmNameSize));
      }
      std::atomic_thread_fence(std::memory_order_acquire);
      if (generation(header_).load(std::memory_order_acquire) == g) return out;
    }
    return {};
  }

  [[nodiscard]] int field(const std::string& name) const {
    const auto names = fields();
    for (std::size_t f = 0; f < names.size(); ++f) {
      if (names[f] == name) return static_cast<int>(f);
    }
    return -1;
  }

  bool get(std::uint64_t i, std::vector<double>& values) const {
    const std::uint32_t cap = header_->capacity;
    for (int attempt = 0; attempt < 8; ++attempt) {
      const std::uint64_t g = generation(header_).load(std::memory_order_acquire);
      if (g & 1) continue;
      const std::uint64_t before = count();
      // Not yet written, or overwritten: the writer starts overwriting slot i % cap (with record
      // i + cap) while the count still reads i + cap, so a count of i + cap already means "gone".
      // Before generation_start, the record has other fields.
      if (i >= before || before - i >= cap || i < atomic64(header_->generation_start).load(std::memory_order_relaxed)) {
        return false;
      }
      const std::uint32_t n = std::min(field_count(header_).load(std::memory_order_relaxed), header_->max_fields);
      values.resize(n);
      load_values(&records_[(i % cap) * header_->max_fields], values.data(), n);
      std::atomic_thread_fence(std::memory_order_acquire);
      const std::uint64_t after = count();
      // The writer didn't start on this slot while we copied it, nor change the fields.
      if (after - i < cap && generation(header_).load(std::memory_order_acquire) == g) return true;
    }
    return false;
  }

  bool latest(std::vector<double>& values) const {
    for (int attempt = 0; attempt < 8; ++attempt) {
      const std::uint64_t n = count();
      if (n == 0) return false;
      if (get(n - 1, values)) return true;
    }
    return false;
  }

 private:
  Mapping mapping_;
  ShmHeader* header_ = nullptr;
  const char* names_ = nullptr;
  const std::uint64_t* records_ = nullptr;
};

ShmReader::ShmReader(const std::string& name) : impl_(std::make_unique<Impl>(name)) {}
ShmReader::~ShmReader() = default;
std::uint64_t ShmReader::count() const { return impl_->count(); }
std::vector<std::string> ShmReader::fields() const { return impl_->fields(); }
int ShmReader::field(const std::string& name) const { return impl_->field(name); }
bool ShmReader::latest(std::vector<double>& values) const { return impl_->latest(values); }
bool ShmReader::get(std::uint64_t i, std::vector<double>& values) const { return impl_->get(i, values); }

}  // namespace oi
