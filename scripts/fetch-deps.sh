#!/usr/bin/env bash
# Downloads the third-party archives listed in cmake/deps.txt into a cache folder (default
# .deps-cache), with patient retries, and checks their hashes. CMake then uses them instead of
# downloading. Useful offline (run once while online) and in CI.
set -euo pipefail
cd "$(dirname "$0")/.."
cache="${1:-.deps-cache}"
mkdir -p "$cache"
sha256() { if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }
# Prebuilt libraries come one per platform: only this computer's (or ONNXRUNTIME_PLATFORM's).
case "$(uname -s)-$(uname -m)" in
  Darwin-arm64) here=osx-arm64 ;;
  Linux-x86_64) here=linux-x64 ;;
  Linux-aarch64) here=linux-aarch64 ;;
  MINGW*|MSYS*|CYGWIN*) here=win-x64 ;;
  *) here=none ;;
esac
here="${ONNXRUNTIME_PLATFORM:-$here}"
grep -v '^#' cmake/deps.txt | while IFS='|' read -r name url hash; do
  [ -z "$name" ] && continue
  case "$name" in onnxruntime-*) [ "$name" = "onnxruntime-$here" ] || continue ;; esac
  file="$cache/$name.tar.gz"
  if [ -f "$file" ] && [ "$(sha256 "$file")" = "$hash" ]; then
    echo "have $name"
    continue
  fi
  for attempt in 1 2 3 4 5 6 7 8; do
    if curl -fsSL --connect-timeout 20 --max-time 300 -o "$file.part" "$url" && [ "$(sha256 "$file.part")" = "$hash" ]; then
      mv "$file.part" "$file"
      echo "got $name"
      break
    fi
    echo "download of $name failed (attempt $attempt), retrying in $((attempt * 15)) s"
    sleep $((attempt * 15))
  done
  [ -f "$file" ] || { echo "could not download $name"; exit 1; }
done
