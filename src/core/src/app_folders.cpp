#include "openiris/app_folders.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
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
  add_unique(out, user_plugin_folder());
  return out;
}

}  // namespace oi
