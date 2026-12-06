#include <cstdlib>
#include <iostream>
#include <string>

#include "langao/utf8.hpp"

int main() {
  using namespace langao;
  int failed = 0;
  auto expect = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "FAIL: " << msg << "\n";
      ++failed;
    }
  };

  std::string genre;
  for (int i = 0; i < 14; ++i) genre.append("\xE4\xB8\x80");
  expect(genre.size() == 42, "fixture byte length");
  const std::string clipped = utf8_clip_bytes(genre, 40);
  expect(clipped.size() == 39, "clip before last starter");
  expect(clipped == genre.substr(0, 39), "clip content");
  expect(utf8_clip("abc", 10) == "abc", "short passthrough");
  expect(utf8_clip(std::string("\xE8\x93\x9D", 3), 2).empty(), "drop incomplete first char");

  std::string dirty = "  hello";
  dirty.push_back('\0');
  dirty += "world  ";
  expect(clip_text(dirty, 5) == "hello", "clip_text strips NUL/trim/limit");
  expect(clip_text(genre, 10).size() == 30, "clip_text by code points");

  if (failed) return EXIT_FAILURE;
  std::cout << "utf8_test ok\n";
  return EXIT_SUCCESS;
}
