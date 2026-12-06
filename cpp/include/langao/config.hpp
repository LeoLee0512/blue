#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace langao {

struct Config {
  std::string host{"0.0.0.0"};
  int port{8080};
  std::string database_url;
  std::string auth_secret;
  std::string key_encryption_secret;
  std::string key_encryption_legacy_secret;
  std::string mail_from;
  std::string smtp_host;
  int smtp_port{465};
  std::string smtp_user;
  std::string smtp_pass;
  std::string web_root{"web"};
  std::string sql_root{"sql"};
  bool auth_enabled{true};
  std::string billing_secret;
};

/** Load from process environment; missing secrets keep placeholders for local smoke. */
Config load_config_from_env();

}  // namespace langao
