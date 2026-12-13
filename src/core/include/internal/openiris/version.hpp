// The program's version and the exact build (SPEC 5.1): written into every recording, log and
// remote hello, so any dataset can be traced to the code that made it.
#pragma once

#include <string>
#include <string_view>

namespace oi {

/// MAJOR.MINOR.PATCH, from the top CMakeLists.txt, e.g. "0.1.0".
[[nodiscard]] std::string_view version();
/// The git commit built from (7 characters), or empty if built without git.
[[nodiscard]] std::string_view git_commit();
/// True if built with changes to tracked files that weren't committed.
[[nodiscard]] bool built_dirty();
/// When this build was made, local time "2026-12-05 11:03": it moves when the commit or the uncommitted changes do.
[[nodiscard]] std::string_view built_time();
/// The version with the build: "0.1.0+b427aaf", "0.1.0+b427aaf.dirty", or "0.1.0" without git.
[[nodiscard]] inline std::string build_id() {
  std::string s(version());
  if (!git_commit().empty()) s += "+" + std::string(git_commit()) + (built_dirty() ? ".dirty" : "");
  return s;
}

}  // namespace oi
