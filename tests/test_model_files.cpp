// Model files are data (PLUGINS-SPEC 16.2): each is noted with its SHA-256.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

#include "openiris/model_files.hpp"

using namespace oi;
namespace fs = std::filesystem;

TEST_CASE("SHA-256 of bytes and files matches known values") {
  REQUIRE(sha256_hex("", 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  REQUIRE(sha256_hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  const std::string long_input(1000, 'a');  // spans several blocks
  REQUIRE(sha256_hex(long_input.data(), long_input.size()) ==
          "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
  const fs::path model = fs::path(OPENIRIS_SOURCE_DIR) / "models" / "saccadejs" / "eye_embedding.onnx";
  if (fs::exists(model)) REQUIRE(sha256_file(model) == "5a1a111e37f97bd50fcffccbf6498bf377700d27cd4e3ea5bc5d237541a3c73a");
}
