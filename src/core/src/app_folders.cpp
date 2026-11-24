#include "openiris/app_folders.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <io.h>
#include <windows.h>
#include <winioctl.h>
#else
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <sys/xattr.h>
#endif

namespace oi {

namespace fs = std::filesystem;

fs::path program_folder() {
  fs::path exe;
#if defined(_WIN32)
  std::wstring buf(MAX_PATH, L'\0');
  for (;;) {
    const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (n == 0) return {};
    if (n < buf.size()) {
      buf.resize(n);
      break;
    }
    buf.resize(buf.size() * 2);  // the path didn't fit
  }
  exe = fs::path(buf);
#elif defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);  // asks for the size
  std::string buf(size, '\0');
  if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
  exe = fs::path(buf.c_str());
#else
  std::error_code ec;
  exe = fs::read_symlink("/proc/self/exe", ec);
  if (ec) return {};
#endif
  std::error_code ec;
  const fs::path real = fs::canonical(exe, ec);  // through symlinks and "..": where it really is
  return (ec ? exe : real).parent_path();
}

std::vector<fs::path> model_folders() {
  std::vector<fs::path> out;
  if (const char* env = std::getenv("OPENIRIS_MODELS"); env && *env) out.emplace_back(env);
  if (const fs::path dir = program_folder(); !dir.empty()) {
#if defined(__APPLE__)
    out.push_back(dir.parent_path() / "Resources" / "models");  // Contents/MacOS -> Contents/Resources
#elif defined(_WIN32)
    out.push_back(dir / "models");
#else
    out.push_back(dir.parent_path() / "share" / "openiris2" / "models");  // bin -> share/openiris2
#endif
  }
  for (const fs::path& plugins : plugin_folders()) out.push_back(plugins / "models");
  out.emplace_back("models");
#if defined(OPENIRIS_MODELS_DIR)
  out.emplace_back(OPENIRIS_MODELS_DIR);
#endif
  return out;
}

std::vector<fs::path> population_folders() {
  std::vector<fs::path> out;
  if (const char* env = std::getenv("OPENIRIS_POPULATIONS"); env && *env) out.emplace_back(env);
  if (const fs::path dir = program_folder(); !dir.empty()) {
#if defined(__APPLE__)
    out.push_back(dir.parent_path() / "Resources" / "populations");
#elif defined(_WIN32)
    out.push_back(dir / "populations");
#else
    out.push_back(dir.parent_path() / "share" / "openiris2" / "populations");
#endif
  }
  for (const fs::path& plugins : plugin_folders()) out.push_back(plugins / "populations");
  out.emplace_back("populations");
#if defined(OPENIRIS_POPULATIONS_DIR)
  out.emplace_back(OPENIRIS_POPULATIONS_DIR);
#endif
  return out;
}

namespace {

void add_unique(std::vector<fs::path>& out, fs::path p) {
  if (p.empty()) return;
  p = p.lexically_normal();
  for (const auto& q : out) {
    if (q == p) return;
  }
  out.push_back(std::move(p));
}

}  // namespace

fs::path user_plugin_folder() {
#if defined(_WIN32)
  if (const char* local = std::getenv("LOCALAPPDATA"); local && *local) return fs::path(local) / "OpenIris2" / "plugins";
  return {};
#else
  const char* home = std::getenv("HOME");
#if defined(__APPLE__)
  if (!home || !*home) return {};
  return fs::path(home) / "Library" / "Application Support" / "OpenIris2" / "plugins";
#else
  if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) return fs::path(xdg) / "openiris2" / "plugins";
  if (!home || !*home) return {};
  return fs::path(home) / ".local" / "share" / "openiris2" / "plugins";
#endif
#endif
}

fs::path preferences_folder() {
  // Tests keep their own (and so never touch this computer's choices).
  if (const char* own = std::getenv("OPENIRIS_PREFERENCES"); own && *own) return fs::path(own);
#if defined(_WIN32)
  if (const char* appdata = std::getenv("APPDATA"); appdata && *appdata) return fs::path(appdata) / "OpenIris2";
  return {};
#else
  const char* home = std::getenv("HOME");
#if defined(__APPLE__)
  if (!home || !*home) return {};
  return fs::path(home) / "Library" / "Application Support" / "OpenIris2";
#else
  if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) return fs::path(xdg) / "OpenIris2";
  if (!home || !*home) return {};
  return fs::path(home) / ".config" / "OpenIris2";
#endif
#endif
}

std::vector<fs::path> plugin_folders() {
  std::vector<fs::path> out;
  if (const char* env = std::getenv("OPENIRIS_PLUGINS"); env && *env) {
#if defined(_WIN32)
    constexpr char kSeparator = ';';
#else
    constexpr char kSeparator = ':';
#endif
    std::string list(env);
    std::size_t start = 0;
    while (start <= list.size()) {
      const std::size_t end = std::min(list.find(kSeparator, start), list.size());
      if (end > start) add_unique(out, fs::path(list.substr(start, end - start)));
      start = end + 1;
    }
  }
  if (const fs::path dir = program_folder(); !dir.empty()) {
#if defined(__APPLE__)
    // In an app: Contents/PlugIns, then a plugins folder next to the app (the build's bin/plugins).
    if (dir.filename() == "MacOS" && dir.parent_path().filename() == "Contents") {
      add_unique(out, dir.parent_path() / "PlugIns");
      add_unique(out, dir.parent_path().parent_path().parent_path() / "plugins");
    }
    add_unique(out, dir / "plugins");
#elif defined(_WIN32)
    add_unique(out, dir / "plugins");
#else
    add_unique(out, dir / "plugins");
    add_unique(out, dir.parent_path() / "lib" / "openiris2" / "plugins");  // bin -> lib/openiris2
#endif
  }
  if (const char* none = std::getenv("OPENIRIS_NO_USER_PLUGINS"); none == nullptr || *none == '\0') {
    add_unique(out, user_plugin_folder());
  }
  return out;
}

namespace {
fs::path home_folder() {
  const char* home = std::getenv("HOME");
#if defined(_WIN32)
  if (!home || !*home) home = std::getenv("USERPROFILE");
#endif
  return home && *home ? fs::path(home) : fs::path(".");
}
}  // namespace

fs::path recommended_data_folder() { return home_folder() / "OpenIris2"; }

fs::path default_data_folder() {
  if (const char* env = std::getenv("OPENIRIS_DATA"); env && *env) return fs::path(env);
  const fs::path current = recommended_data_folder();
  const fs::path before = home_folder() / "Documents" / "OpenIris2";  // the default until 2026-11-10
  std::error_code ec;
  if (!fs::exists(current, ec) && fs::is_directory(before, ec)) {
    // Sessions or profiles there: keep using it. Only logs (written by every run): start afresh.
    for (const auto& entry : fs::directory_iterator(before, ec)) {
      if (entry.path().filename() != "logs" && entry.path().filename().string().rfind('.', 0) != 0) return before;
    }
  }
  return current;
}

std::string cloud_sync_of(const fs::path& folder) {
  std::error_code ec;
  fs::path p = fs::absolute(folder, ec);
  if (ec) return {};
  p = p.lexically_normal();
#if defined(__APPLE__)
  // The folder may not exist yet: look at it and every folder above it.
  for (fs::path at = p; !at.empty(); at = at.parent_path()) {
    char value[512] = {};
    const ssize_t n = getxattr(at.c_str(), "com.apple.file-provider-domain-id", value, sizeof value - 1, 0, 0);
    if (n > 0) {
      const std::string domain(value, static_cast<std::size_t>(n));
      if (domain.find("CloudDocs") != std::string::npos) return "iCloud Drive";
      if (domain.find("dropbox") != std::string::npos) return "Dropbox";
      if (domain.find("google") != std::string::npos) return "Google Drive";
      if (domain.find("OneDrive") != std::string::npos || domain.find("onedrive") != std::string::npos) return "OneDrive";
      return "a cloud service";
    }
    if (at == at.parent_path()) break;
  }
  return {};
#elif defined(_WIN32)
  for (const char* var : {"OneDrive", "OneDriveConsumer", "OneDriveCommercial"}) {
    const char* root = std::getenv(var);
    if (!root || !*root) continue;
    const std::string synced = fs::path(root).lexically_normal().string();
    const std::string here = p.string();
    if (here.size() >= synced.size() && _strnicmp(here.c_str(), synced.c_str(), synced.size()) == 0) return "OneDrive";
  }
  return {};
#else
  (void)p;
  return {};
#endif
}

namespace {
// The folder, or the nearest one above it that exists.
fs::path existing(const fs::path& folder) {
  std::error_code ec;
  fs::path p = fs::absolute(folder, ec);
  if (ec) return {};
  p = p.lexically_normal();
  while (!p.empty() && !fs::exists(p, ec) && p != p.parent_path()) p = p.parent_path();
  return fs::exists(p, ec) ? p : fs::path();
}
}  // namespace

double disk_free_bytes(const fs::path& folder) {
  const fs::path p = existing(folder);
  if (p.empty()) return -1;
  std::error_code ec;
  const fs::space_info s = fs::space(p, ec);
  if (ec || s.available == static_cast<std::uintmax_t>(-1)) return -1;
  return static_cast<double>(s.available);
}

double measure_write_speed(const fs::path& folder, std::size_t bytes) {
  const fs::path dir = existing(folder);
  if (dir.empty() || bytes == 0) return 0;
  const fs::path file = dir / ".openiris-write-test.tmp";
  std::FILE* f = nullptr;
#if defined(_WIN32)
  if (_wfopen_s(&f, file.wstring().c_str(), L"wb") != 0) f = nullptr;
#else
  f = std::fopen(file.c_str(), "wb");
#endif
  if (f == nullptr) return 0;
  // Data that doesn't compress, in blocks like a recording's.
  std::vector<unsigned char> block(std::size_t{4} << 20);
  std::uint32_t x = 2463534242u;
  for (auto& b : block) {
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    b = static_cast<unsigned char>(x);
  }
  const auto t0 = std::chrono::steady_clock::now();
  bool ok = true;
  for (std::size_t done = 0; done < bytes && ok; done += block.size()) {
    ok = std::fwrite(block.data(), 1, std::min(block.size(), bytes - done), f) == std::min(block.size(), bytes - done);
  }
  ok = ok && std::fflush(f) == 0;
  // Onto the disk itself: the system's cache would otherwise take it all at once.
#if defined(_WIN32)
  ok = ok && _commit(_fileno(f)) == 0;
#else
  ok = ok && ::fsync(::fileno(f)) == 0;
#endif
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::fclose(f);
  std::error_code ec;
  fs::remove(file, ec);
  return ok && seconds > 0 ? static_cast<double>(bytes) / seconds : 0;
}

std::string usb_drive_of(const fs::path& folder) {
#if defined(_WIN32)
  std::error_code ec;
  fs::path p = fs::absolute(folder, ec);
  if (ec) return {};
  p = p.lexically_normal();
  // The folder may not exist yet: the nearest folder above it that does is on the same drive.
  while (!p.empty() && !fs::exists(p, ec) && p != p.parent_path()) p = p.parent_path();
  wchar_t mount[MAX_PATH] = {};
  wchar_t volume[MAX_PATH] = {};
  if (!GetVolumePathNameW(p.wstring().c_str(), mount, MAX_PATH)) return {};
  if (!GetVolumeNameForVolumeMountPointW(mount, volume, MAX_PATH)) return {};  // a network share: no
  std::wstring device(volume);  // \\?\Volume{...}\ : opened without the last backslash
  if (!device.empty() && device.back() == L'\\') device.pop_back();
  // No access asked: only the drive's description is read, which needs no rights.
  HANDLE h = CreateFileW(device.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return {};
  STORAGE_PROPERTY_QUERY query{};
  query.PropertyId = StorageDeviceProperty;
  query.QueryType = PropertyStandardQuery;
  alignas(STORAGE_DEVICE_DESCRIPTOR) unsigned char buffer[1024] = {};
  DWORD got = 0;
  const BOOL ok = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof query, buffer, sizeof buffer, &got, nullptr);
  CloseHandle(h);
  if (!ok || got < sizeof(STORAGE_DEVICE_DESCRIPTOR)) return {};
  const auto* d = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buffer);
  if (d->BusType != BusTypeUsb) return {};
  // The drive's own name, as its maker gives it (vendor and product, trimmed).
  auto text_at = [&](DWORD offset) {
    std::string s;
    if (offset == 0 || offset >= got) return s;
    for (const char* c = reinterpret_cast<const char*>(buffer) + offset; c < reinterpret_cast<const char*>(buffer) + got && *c; ++c) {
      s += *c;
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
  };
  std::string name = text_at(d->VendorIdOffset);
  const std::string product = text_at(d->ProductIdOffset);
  if (!product.empty()) name += (name.empty() ? "" : " ") + product;
  return name.empty() ? "a USB drive" : name;
#else
  (void)folder;
  return {};
#endif
}

}  // namespace oi
