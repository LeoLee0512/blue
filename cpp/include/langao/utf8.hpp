#pragma once

#include <string>
#include <string_view>

namespace langao {

/** Truncate to at most max_bytes without splitting a UTF-8 code point. */
inline std::string utf8_clip_bytes(std::string_view input, std::size_t max_bytes) {
  if (input.size() <= max_bytes) return std::string(input);
  std::size_t end = max_bytes;
  while (end > 0 && (static_cast<unsigned char>(input[end]) & 0xC0) == 0x80) {
    --end;
  }
  return std::string(input.substr(0, end));
}

/** Match Node clip(): strip NULs, trim, then keep at most max Unicode code points. */
inline std::string clip_text(std::string_view input, std::size_t max_code_points) {
  std::string cleaned;
  cleaned.reserve(input.size());
  for (char c : input) {
    if (c != '\0') cleaned.push_back(c);
  }
  // trim
  std::size_t b = 0;
  while (b < cleaned.size() && (cleaned[b] == ' ' || cleaned[b] == '\t' || cleaned[b] == '\n' || cleaned[b] == '\r')) {
    ++b;
  }
  std::size_t e = cleaned.size();
  while (e > b && (cleaned[e - 1] == ' ' || cleaned[e - 1] == '\t' || cleaned[e - 1] == '\n' || cleaned[e - 1] == '\r')) {
    --e;
  }
  cleaned = cleaned.substr(b, e - b);

  std::string out;
  out.reserve(cleaned.size());
  std::size_t count = 0;
  for (std::size_t i = 0; i < cleaned.size() && count < max_code_points;) {
    const auto c = static_cast<unsigned char>(cleaned[i]);
    std::size_t width = 1;
    if ((c & 0x80) == 0) width = 1;
    else if ((c & 0xE0) == 0xC0) width = 2;
    else if ((c & 0xF0) == 0xE0) width = 3;
    else if ((c & 0xF8) == 0xF0) width = 4;
    if (i + width > cleaned.size()) break;
    out.append(cleaned, i, width);
    i += width;
    ++count;
  }
  return out;
}

/** @deprecated alias kept for older call sites / tests */
inline std::string utf8_clip(std::string_view input, std::size_t max_bytes) {
  return utf8_clip_bytes(input, max_bytes);
}

}  // namespace langao
