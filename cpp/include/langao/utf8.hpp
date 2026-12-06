#pragma once

#include <string>
#include <string_view>

namespace langao {

/** Truncate to at most max_bytes without splitting a UTF-8 code point. */
inline std::string utf8_clip(std::string_view input, std::size_t max_bytes) {
  if (input.size() <= max_bytes) return std::string(input);
  std::size_t end = max_bytes;
  while (end > 0 && (static_cast<unsigned char>(input[end]) & 0xC0) == 0x80) {
    --end;
  }
  return std::string(input.substr(0, end));
}

}  // namespace langao
