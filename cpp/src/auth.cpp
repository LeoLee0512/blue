#include "langao/auth.hpp"

#include <array>
#include <sstream>
#include <string>
#include <vector>

#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

namespace langao {
namespace {

std::string to_hex(const unsigned char* data, std::size_t len) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out(len * 2, '\0');
  for (std::size_t i = 0; i < len; ++i) {
    out[i * 2] = kHex[(data[i] >> 4) & 0xf];
    out[i * 2 + 1] = kHex[data[i] & 0xf];
  }
  return out;
}

std::string hmac_sha256_hex(std::string_view key, std::string_view msg) {
  unsigned int len = 0;
  std::array<unsigned char, EVP_MAX_MD_SIZE> out{};
  HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()),
       reinterpret_cast<const unsigned char*>(msg.data()), msg.size(), out.data(), &len);
  return to_hex(out.data(), len);
}

std::string random_id(std::string_view prefix) {
  std::array<unsigned char, 16> buf{};
  RAND_bytes(buf.data(), static_cast<int>(buf.size()));
  return std::string(prefix) + "_" + to_hex(buf.data(), buf.size());
}

}  // namespace

AuthService::AuthService(Database& db, Config cfg) : db_(db), cfg_(std::move(cfg)) {}

std::string AuthService::issue_session(const SessionUser& user) {
  const std::string nonce = random_id("s");
  const std::string payload = std::string(user.id) + "|" + user.email + "|" + nonce;
  const std::string sig = hmac_sha256_hex(cfg_.auth_secret, payload);
  return payload + "|" + sig;
}

std::optional<SessionUser> AuthService::user_from_session_token(std::string_view token) {
  // format: id|email|nonce|sig
  std::vector<std::string> parts;
  std::string cur;
  for (char c : token) {
    if (c == '|') {
      parts.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  parts.push_back(cur);
  if (parts.size() != 4) return std::nullopt;
  const std::string payload = parts[0] + "|" + parts[1] + "|" + parts[2];
  const std::string expect = hmac_sha256_hex(cfg_.auth_secret, payload);
  if (expect != parts[3]) return std::nullopt;
  SessionUser user;
  user.id = parts[0];
  user.email = parts[1];
  user.name = parts[1];
  user.email_verified = true;
  return user;
}

bool AuthService::verify_session_cookie(std::string_view cookie_header, SessionUser& out) {
  const std::string key = std::string(kSessionCookie) + "=";
  const auto pos = cookie_header.find(key);
  if (pos == std::string_view::npos) return false;
  auto start = pos + key.size();
  auto end = cookie_header.find(';', start);
  const auto token = cookie_header.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
  auto user = user_from_session_token(token);
  if (!user) return false;
  out = *user;
  return true;
}

SessionUser AuthService::ensure_dev_user() {
  SessionUser user;
  user.id = "dev-user";
  user.email = "dev-user@localhost";
  user.name = "Dev User";
  user.email_verified = true;
  if (db_.connected()) {
    db_.exec(
        "insert into \"user\" (id, name, email, \"emailVerified\") "
        "values ('dev-user', 'Dev User', 'dev-user@localhost', true) "
        "on conflict (id) do nothing");
  }
  return user;
}

}  // namespace langao
