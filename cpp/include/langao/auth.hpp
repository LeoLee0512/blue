#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "langao/config.hpp"
#include "langao/db.hpp"

namespace langao {

inline constexpr std::string_view kDeleteAccountConfirm = "注销账号";
inline constexpr std::string_view kSessionCookie = "langao_session";
inline constexpr int kSessionTtlSeconds = 60 * 60 * 24 * 14;

struct SessionUser {
  std::string id;
  std::string email;
  std::string name;
  bool email_verified{false};
};

struct AuthResult {
  bool ok{false};
  std::string error;
  SessionUser user;
  std::string session_token;  // raw token for Set-Cookie
};

/** Exact cookie name match (not substring). Exposed for tests. */
std::optional<std::string> extract_cookie(std::string_view cookie_header, std::string_view name);

std::string hash_password(std::string_view password);
bool verify_password(std::string_view password, std::string_view stored);

class AuthService {
 public:
  AuthService(Database& db, Config cfg);

  AuthResult register_user(std::string_view email, std::string_view password, std::string_view name,
                           bool adult_confirmed);
  AuthResult login(std::string_view email, std::string_view password);
  bool logout(std::string_view session_token);

  std::optional<SessionUser> user_from_session_token(std::string_view token);
  bool verify_session_cookie(std::string_view cookie_header, SessionUser& out);

  std::string set_cookie_header(std::string_view token, bool clear = false) const;

  /** Dev-only when auth_enabled=false. */
  SessionUser ensure_dev_user();

 private:
  std::string create_session(const SessionUser& user);
  Database& db_;
  Config cfg_;
};

}  // namespace langao
