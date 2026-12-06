#include "langao/auth.hpp"

#include <array>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <vector>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include "langao/base64url.hpp"
#include "langao/errors.hpp"
#include "langao/utf8.hpp"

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

std::string random_id(std::string_view prefix, std::size_t bytes = 16) {
  std::vector<unsigned char> buf(bytes);
  if (RAND_bytes(buf.data(), static_cast<int>(buf.size())) != 1) {
    throw AppError("随机数失败");
  }
  return std::string(prefix) + "_" + to_hex(buf.data(), buf.size());
}

std::string trim_ascii(std::string_view s) {
  std::size_t b = 0;
  while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  std::size_t e = s.size();
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return std::string(s.substr(b, e - b));
}

std::string lower_email(std::string_view email) {
  std::string out = trim_ascii(email);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool looks_like_email(std::string_view email) {
  const auto at = email.find('@');
  if (at == std::string_view::npos || at == 0 || at + 1 >= email.size()) return false;
  return email.find('.', at) != std::string_view::npos;
}

}  // namespace

std::optional<std::string> extract_cookie(std::string_view cookie_header, std::string_view name) {
  std::size_t i = 0;
  while (i < cookie_header.size()) {
    while (i < cookie_header.size() && (cookie_header[i] == ' ' || cookie_header[i] == ';')) ++i;
    if (i >= cookie_header.size()) break;
    std::size_t eq = cookie_header.find('=', i);
    std::size_t end = cookie_header.find(';', i);
    if (end == std::string_view::npos) end = cookie_header.size();
    if (eq == std::string_view::npos || eq > end) {
      i = end;
      continue;
    }
    auto key = trim_ascii(cookie_header.substr(i, eq - i));
    if (key == name) {
      return std::string(cookie_header.substr(eq + 1, end - (eq + 1)));
    }
    i = end;
  }
  return std::nullopt;
}

std::string hash_password(std::string_view password) {
  std::array<unsigned char, 16> salt{};
  if (RAND_bytes(salt.data(), static_cast<int>(salt.size())) != 1) throw AppError("随机数失败");
  std::array<unsigned char, 32> out{};
  if (PKCS5_PBKDF2_HMAC(password.data(), static_cast<int>(password.size()), salt.data(),
                        static_cast<int>(salt.size()), 100000, EVP_sha256(), static_cast<int>(out.size()),
                        out.data()) != 1) {
    throw AppError("密码哈希失败");
  }
  return "pbkdf2_sha256$100000$" + to_base64url(salt.data(), salt.size()) + "$" +
         to_base64url(out.data(), out.size());
}

bool verify_password(std::string_view password, std::string_view stored) {
  // pbkdf2_sha256$iters$salt$hash
  std::vector<std::string> parts;
  std::string cur;
  for (char c : stored) {
    if (c == '$') {
      parts.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  parts.push_back(cur);
  if (parts.size() != 4 || parts[0] != "pbkdf2_sha256") return false;
  int iters = 0;
  try {
    iters = std::stoi(parts[1]);
  } catch (...) {
    return false;
  }
  if (iters < 10000) return false;
  const auto salt = from_base64url(parts[2]);
  const auto expect = from_base64url(parts[3]);
  if (salt.empty() || expect.size() != 32) return false;
  std::array<unsigned char, 32> out{};
  if (PKCS5_PBKDF2_HMAC(password.data(), static_cast<int>(password.size()), salt.data(),
                        static_cast<int>(salt.size()), iters, EVP_sha256(), static_cast<int>(out.size()),
                        out.data()) != 1) {
    return false;
  }
  return CRYPTO_memcmp(out.data(), expect.data(), expect.size()) == 0;
}

AuthService::AuthService(Database& db, Config cfg) : db_(db), cfg_(std::move(cfg)) {}

std::string AuthService::create_session(const SessionUser& user) {
  const std::string sid = random_id("sess");
  const std::string token = random_id("tok", 24);
  if (!db_.connected()) {
    // Signed fallback for no-DB smoke; still exact-cookie verified via HMAC envelope.
    const std::string payload = std::string(user.id) + "|" + user.email + "|" + token;
    unsigned int len = 0;
    std::array<unsigned char, EVP_MAX_MD_SIZE> mac{};
    HMAC(EVP_sha256(), cfg_.auth_secret.data(), static_cast<int>(cfg_.auth_secret.size()),
         reinterpret_cast<const unsigned char*>(payload.data()), payload.size(), mac.data(), &len);
    return payload + "|" + to_hex(mac.data(), len);
  }
  db_.query(
      "insert into session (id, \"expiresAt\", token, \"userId\") "
      "values ($1, now() + interval '14 days', $2, $3)",
      {sid, token, user.id});
  if (!db_.last_ok()) throw AppError("登录会话没有建立");
  return token;
}

AuthResult AuthService::register_user(std::string_view email, std::string_view password,
                                      std::string_view name, bool adult_confirmed) {
  AuthResult out;
  if (!adult_confirmed) {
    out.error = std::string(kSignupConfirmError);
    return out;
  }
  const std::string em = lower_email(email);
  if (!looks_like_email(em)) {
    out.error = "请填写有效邮箱";
    return out;
  }
  if (password.size() < 8) {
    out.error = "密码至少 8 位";
    return out;
  }
  if (!db_.connected()) {
    out.error = "数据库未连接";
    return out;
  }
  auto existing = db_.query("select id from \"user\" where email = $1 limit 1", {em});
  if (!existing.empty()) {
    out.error = "这个邮箱已经注册过了";
    return out;
  }
  const std::string uid = random_id("user");
  std::string display = clip_text(name, 80);
  if (display.empty()) display = em.substr(0, em.find('@'));
  const std::string hashed = hash_password(password);
  // One statement so a unique-email race cannot leave a user without a password.
  auto inserted = db_.query(
      "with new_user as ("
      "  insert into \"user\" (id, name, email, \"emailVerified\") values ($1, $2, $3, true) returning id"
      ") insert into account (id, \"accountId\", \"providerId\", \"userId\", password) "
      "select $4, $5, 'credential', id, $6 from new_user returning \"userId\"",
      {uid, display, em, random_id("acc"), em, hashed});
  if (inserted.empty() || !db_.last_ok()) {
    out.error = "注册没有完成";
    return out;
  }

  out.ok = true;
  out.user = SessionUser{uid, em, display, true};
  out.session_token = create_session(out.user);
  return out;
}

AuthResult AuthService::login(std::string_view email, std::string_view password) {
  AuthResult out;
  if (!db_.connected()) {
    out.error = "数据库未连接";
    return out;
  }
  const std::string em = lower_email(email);
  auto rows = db_.query(
      "select a.password, u.id, u.email, u.name, u.\"emailVerified\"::text "
      "from account a join \"user\" u on u.id = a.\"userId\" "
      "where a.\"providerId\" = 'credential' and a.\"accountId\" = $1 limit 1",
      {em});
  if (rows.empty() || rows[0].cols.size() < 5) {
    // Spend a hash so missing accounts don't return faster than a wrong password.
    static const std::string dummy = hash_password("not-a-real-password");
    verify_password(password, dummy);
    out.error = "邮箱或密码不对";
    return out;
  }
  if (!verify_password(password, rows[0].cols[0])) {
    out.error = "邮箱或密码不对";
    return out;
  }
  out.ok = true;
  out.user.id = rows[0].cols[1];
  out.user.email = rows[0].cols[2];
  out.user.name = rows[0].cols[3];
  out.user.email_verified = rows[0].cols[4] == "t" || rows[0].cols[4] == "true" || rows[0].cols[4] == "1";
  out.session_token = create_session(out.user);
  return out;
}

bool AuthService::logout(std::string_view session_token) {
  if (!db_.connected() || session_token.empty()) return false;
  auto rows = db_.query("delete from session where token = $1 returning id", {std::string(session_token)});
  return !rows.empty();
}

std::optional<SessionUser> AuthService::user_from_session_token(std::string_view token) {
  if (token.empty()) return std::nullopt;

  if (db_.connected()) {
    auto rows = db_.query(
        "select u.id, u.email, u.name, u.\"emailVerified\"::text "
        "from session s join \"user\" u on u.id = s.\"userId\" "
        "where s.token = $1 and s.\"expiresAt\" > now() limit 1",
        {std::string(token)});
    if (rows.empty() || rows[0].cols.size() < 4) return std::nullopt;
    SessionUser user;
    user.id = rows[0].cols[0];
    user.email = rows[0].cols[1];
    user.name = rows[0].cols[2];
    user.email_verified = rows[0].cols[3] == "t" || rows[0].cols[3] == "true" || rows[0].cols[3] == "1";
    return user;
  }

  // HMAC fallback envelope: id|email|nonce|sig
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
  unsigned int len = 0;
  std::array<unsigned char, EVP_MAX_MD_SIZE> mac{};
  HMAC(EVP_sha256(), cfg_.auth_secret.data(), static_cast<int>(cfg_.auth_secret.size()),
       reinterpret_cast<const unsigned char*>(payload.data()), payload.size(), mac.data(), &len);
  const std::string expect = to_hex(mac.data(), len);
  if (expect.size() != parts[3].size() ||
      CRYPTO_memcmp(expect.data(), parts[3].data(), expect.size()) != 0) {
    return std::nullopt;
  }
  SessionUser user;
  user.id = parts[0];
  user.email = parts[1];
  user.name = parts[1];
  user.email_verified = true;
  return user;
}

bool AuthService::verify_session_cookie(std::string_view cookie_header, SessionUser& out) {
  auto token = extract_cookie(cookie_header, kSessionCookie);
  if (!token) return false;
  auto user = user_from_session_token(*token);
  if (!user) return false;
  out = *user;
  return true;
}

std::string AuthService::set_cookie_header(std::string_view token, bool clear) const {
  std::ostringstream ss;
  ss << kSessionCookie << '=';
  if (!clear) ss << token;
  ss << "; Path=/; HttpOnly; SameSite=Lax";
  if (clear) ss << "; Max-Age=0";
  else ss << "; Max-Age=" << kSessionTtlSeconds;
  // Secure only when public URL looks like https (BETTER_AUTH_URL / LANGAO_PUBLIC_URL).
  const char* public_url = std::getenv("BETTER_AUTH_URL");
  if (!public_url) public_url = std::getenv("LANGAO_PUBLIC_URL");
  if (public_url && std::string_view(public_url).starts_with("https://")) ss << "; Secure";
  return ss.str();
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
