// openiris2-convert: makes standard video files from a session's camera videos (spec 15.4), or
// OpenIris frame files back from them. Runs the ffmpeg program.
//
//   openiris2-convert SESSION_FOLDER... [--to mkv,mp4] [--verify] [--overwrite] [--crf N] [--ffmpeg PATH]
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#include "openiris/camera_video.hpp"

namespace fs = std::filesystem;

namespace {

void usage(const char* program) {
  std::fprintf(stderr,
               "usage: %s SESSION_FOLDER... [options]\n"
               "\n"
               "Writes each camera's video in other formats, next to the original:\n"
               "  .mkv    FFV1, lossless: every pixel as recorded (Python, VLC, ffmpeg)\n"
               "  .avi    uncompressed, lossless: large, opens everywhere (players, MATLAB, Fiji); no ffmpeg needed\n"
               "  .mp4    H.264, lossy: close to the original, opens everywhere (MATLAB, QuickTime)\n"
               "  .oivid  OpenIris's own, lossless: to track a session recorded as .mkv or .mp4 again\n"
               "Frame i of a camera's video (from 0) is that camera's i-th row in _frames.tsv.\n"
               "\n"
               "  --to LIST       formats to write, from mkv, mp4, avi, oivid (default: mkv,mp4)\n"
               "  --verify        read each new video back and compare it with the original\n"
               "  --overwrite     replace videos that exist (they're kept otherwise)\n"
               "  --crf N         H.264 quality, 0 (best) to 51 (default: 18, which looks like the original)\n"
               "  --ffmpeg PATH   the ffmpeg program (default: OPENIRIS_FFMPEG, the PATH, or where installers put it)\n",
               program);
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> folders;
  oi::ConvertOptions options;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "-h" || a == "--help") {
      usage(argv[0]);
      return 0;
    } else if (a == "--to" && i + 1 < argc) {
      options.to.clear();
      std::stringstream ss(argv[++i]);
      std::string item;
      while (std::getline(ss, item, ',')) {
        const auto f = oi::parse_video_format(item);
        if (!f) {
          std::fprintf(stderr, "unknown format %s (mkv, mp4, avi or oivid)\n", item.c_str());
          return 2;
        }
        options.to.push_back(*f);
      }
    } else if (a == "--verify") {
      options.verify = true;
    } else if (a == "--overwrite") {
      options.overwrite = true;
    } else if (a == "--crf" && i + 1 < argc) {
      options.crf = std::atoi(argv[++i]);
    } else if (a == "--ffmpeg" && i + 1 < argc) {
      options.ffmpeg = argv[++i];
    } else if (!a.empty() && a[0] == '-') {
      std::fprintf(stderr, "unknown option %s\n", a.c_str());
      usage(argv[0]);
      return 2;
    } else {
      folders.push_back(a);
    }
  }
  if (folders.empty() || options.to.empty()) {
    usage(argv[0]);
    return 2;
  }
  if (options.ffmpeg.empty()) options.ffmpeg = oi::find_ffmpeg();
  if (!options.ffmpeg.empty()) std::printf("ffmpeg: %s\n", options.ffmpeg.string().c_str());
  options.log = [](const std::string& s) {
    std::printf("%s\n", s.c_str());
    std::fflush(stdout);
  };
  int failed = 0;
  for (const auto& folder : folders) {
    std::printf("%s\n", folder.c_str());
    try {
      oi::convert_session(folder, options);
    } catch (const std::exception& e) {
      std::fprintf(stderr, "error: %s\n", e.what());
      ++failed;
    }
  }
  return failed ? 1 : 0;
}
