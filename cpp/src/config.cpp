#include "langao/config.hpp"

#include <cstdlib>

namespace langao {
namespace {

std::string env_or(const char* name, std::string fallback) {
  if (const char* value = std::getenv(name); value && *value) {
    return value;
  }
  return fallback;
}

int env_int(const char* name, int fallback) {
  if (const char* value = std::getenv(name); value && *value) {
    try {
      return std::stoi(value);
    } catch (...) {
      return fallback;
    }
  }
  return fallback;
}

bool env_bool(const char* name, bool fallback) {
  if (const char* value = std::getenv(name); value && *value) {
    const std::string v{value};
    if (v == "1" || v == "true" || v == "TRUE" || v == "yes") return true;
    if (v == "0" || v == "false" || v == "FALSE" || v == "no") return false;
  }
  return fallback;
}

}  // namespace

Config load_config_from_env() {
  Config cfg;
  cfg.host = env_or("LANGAO_HOST", "0.0.0.0");
  cfg.port = env_int("LANGAO_PORT", 8080);
  cfg.database_url = env_or("DATABASE_URL", "");
  cfg.auth_secret = env_or("BETTER_AUTH_SECRET", env_or("LANGAO_AUTH_SECRET", "dev-auth-secret-change-me"));
  cfg.key_encryption_secret =
      env_or("KEY_ENCRYPTION_SECRET", "dev-key-encryption-secret-change-me-32b");
  cfg.key_encryption_legacy_secret = env_or("KEY_ENCRYPTION_LEGACY_SECRET", "");
  cfg.mail_from = env_or("MAIL_FROM", "");
  cfg.smtp_host = env_or("SMTP_HOST", "");
  cfg.smtp_port = env_int("SMTP_PORT", 465);
  cfg.smtp_user = env_or("SMTP_USER", "");
  cfg.smtp_pass = env_or("SMTP_PASS", "");
  cfg.web_root = env_or("LANGAO_WEB_ROOT", "web");
  cfg.sql_root = env_or("LANGAO_SQL_ROOT", "sql");
  cfg.auth_enabled = env_bool("VITE_AUTH_ENABLED", env_bool("LANGAO_AUTH_ENABLED", true));
  cfg.billing_secret = env_or("LANGAO_BILLING_SECRET", "");
  return cfg;
}

}  // namespace langao
