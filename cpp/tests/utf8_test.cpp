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

  // Build 14 three-byte characters as raw UTF-8 bytes so the fixture is encoding-stable.
  std::string genre;
  for (int i = 0; i < 14; ++i) {
    genre.append("\xE4\xB8\x80");  // U+4E00 一
  }
  expect(genre.size() == 42, "fixture byte length");
  const std::string clipped = utf8_clip(genre, 40);
  expect(clipped.size() == 39, "clip before last starter");
  expect(clipped == genre.substr(0, 39), "clip content");
  expect(utf8_clip("abc", 10) == "abc", "short passthrough");
  expect(utf8_clip(std::string("\xE8\x93\x9D", 3), 2).empty(), "drop incomplete first char");

  if (failed) return EXIT_FAILURE;
  std::cout << "utf8_test ok\n";
  return EXIT_SUCCESS;
}
