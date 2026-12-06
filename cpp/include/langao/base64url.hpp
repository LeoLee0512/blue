#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace langao {

inline std::string to_base64url(const unsigned char* data, std::size_t len) {
  static constexpr char kTable[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string out;
  out.reserve((len + 2) / 3 * 4);
  std::size_t i = 0;
  while (i + 3 <= len) {
    const unsigned int n = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2];
    out.push_back(kTable[(n >> 18) & 63]);
    out.push_back(kTable[(n >> 12) & 63]);
    out.push_back(kTable[(n >> 6) & 63]);
    out.push_back(kTable[n & 63]);
    i += 3;
  }
  const std::size_t rem = len - i;
  if (rem == 1) {
    const unsigned int n = data[i] << 16;
    out.push_back(kTable[(n >> 18) & 63]);
    out.push_back(kTable[(n >> 12) & 63]);
  } else if (rem == 2) {
    const unsigned int n = (data[i] << 16) | (data[i + 1] << 8);
    out.push_back(kTable[(n >> 18) & 63]);
    out.push_back(kTable[(n >> 12) & 63]);
    out.push_back(kTable[(n >> 6) & 63]);
  }
  return out;
}

inline int b64url_value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '-') return 62;
  if (c == '_') return 63;
  return -1;
}

inline std::vector<unsigned char> from_base64url(std::string_view in) {
  std::vector<unsigned char> out;
  out.reserve(in.size() * 3 / 4);
  int val = 0;
  int valb = -8;
  for (char c : in) {
    if (c == '=') break;
    const int d = b64url_value(c);
    if (d < 0) return {};
    val = (val << 6) | d;
    valb += 6;
    if (valb >= 0) {
      out.push_back(static_cast<unsigned char>((val >> valb) & 0xff));
      valb -= 8;
    }
  }
  return out;
}

}  // namespace langao
