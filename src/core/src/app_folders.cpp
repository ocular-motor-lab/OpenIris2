#include "openiris/app_folders.hpp"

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
  out.emplace_back("models");
#if defined(OPENIRIS_MODELS_DIR)
  out.emplace_back(OPENIRIS_MODELS_DIR);
#endif
  return out;
}

}  // namespace oi
