#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "langao/config.hpp"
#include "langao/db.hpp"

namespace langao {

inline constexpr std::string_view kDeleteAccountConfirm = "注销账号";
inline constexpr std::string_view kSessionCookie = "langao_session";

struct SessionUser {
  std::string id;
  std::string email;
  std::string name;
  bool email_verified{false};
};

class AuthService {
 public:
  AuthService(Database& db, Config cfg);

  std::optional<SessionUser> user_from_session_token(std::string_view token);
  std::string issue_session(const SessionUser& user);
  bool verify_session_cookie(std::string_view cookie_header, SessionUser& out);

  /** Dev-only when auth_enabled=false. */
  SessionUser ensure_dev_user();

 private:
  Database& db_;
  Config cfg_;
};

}  // namespace langao
