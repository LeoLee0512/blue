#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <unordered_set>
#include <vector>

#include "langao/auth.hpp"
#include "langao/config.hpp"
#include "langao/db.hpp"
#include "langao/engine.hpp"
#include "langao/http_server.hpp"
#include "langao/store.hpp"
#include "langao/whitelist.hpp"

namespace {

bool is_production() {
  if (const char* env = std::getenv("LANGAO_ENV"); env && std::string(env) == "production") return true;
  if (const char* node = std::getenv("NODE_ENV"); node && std::string(node) == "production") return true;
  return false;
}

void assert_production_secrets(const langao::Config& cfg) {
  if (!is_production()) return;
  static const std::unordered_set<std::string> placeholders = {
      "dev-auth-secret-change-me",
      "dev-key-encryption-secret-change-me-32b",
      "replace-with-a-long-random-string",
      "replace-with-a-different-long-random-string",
      "dev-billing-secret-change-me",
  };
  if (cfg.database_url.empty()) {
    throw std::runtime_error("[langao] 生产环境缺少 DATABASE_URL");
  }
  if (cfg.auth_secret.size() < 32 || placeholders.count(cfg.auth_secret)) {
    throw std::runtime_error("[langao] 生产环境 AUTH 密钥太弱或仍是占位符");
  }
  if (cfg.key_encryption_secret.size() < 32 || placeholders.count(cfg.key_encryption_secret)) {
    throw std::runtime_error("[langao] 生产环境 KEY_ENCRYPTION_SECRET 太弱或仍是占位符");
  }
  if (!cfg.billing_secret.empty() &&
      (cfg.billing_secret.size() < 32 || placeholders.count(cfg.billing_secret))) {
    throw std::runtime_error("[langao] 生产环境 LANGAO_BILLING_SECRET 太弱或仍是占位符");
  }
}

}  // namespace

int main() {
  using namespace langao;

  try {
    const Config cfg = load_config_from_env();
    assert_production_secrets(cfg);

    Database db(cfg.database_url);

    if (!cfg.database_url.empty() && !db.connected()) {
      std::cerr << "database connect failed: " << db.last_error() << '\n';
      if (is_production() || cfg.auth_enabled) return EXIT_FAILURE;
    } else if (db.connected()) {
      std::vector<std::filesystem::path> sqls;
      std::error_code ec;
      for (const auto& entry : std::filesystem::directory_iterator(cfg.sql_root, ec)) {
        if (ec) break;
        if (entry.path().extension() == ".sql") sqls.push_back(entry.path());
      }
      std::sort(sqls.begin(), sqls.end());
      if (sqls.empty()) {
        std::cerr << "no schema files in " << cfg.sql_root << '\n';
        if (is_production() || cfg.auth_enabled) return EXIT_FAILURE;
      }
      for (const auto& file : sqls) {
        if (!db.exec_file(file.string())) {
          std::cerr << "schema apply failed: " << file.string() << " " << db.last_error() << '\n';
          if (is_production() || cfg.auth_enabled) return EXIT_FAILURE;
          break;
        }
      }
    } else {
      std::cerr << "DATABASE_URL unset — running without persistence\n";
      if (cfg.auth_enabled) {
        std::cerr << "auth enabled but no database; refusing start\n";
        return EXIT_FAILURE;
      }
    }

    SecretBoxConfig secrets{
        .encryption_secret = cfg.key_encryption_secret,
        .legacy_secret = cfg.key_encryption_legacy_secret,
        .auth_secret = cfg.auth_secret,
    };

    Store store(db, secrets);
    AuthService auth(db, cfg);
    Engine engine(db, secrets);
    HttpServer server(cfg, db, store, auth, engine);

    std::cout << "models whitelisted: " << listed_model_count() << '\n';
    if (!server.listen()) {
      std::cerr << "failed to bind " << cfg.host << ':' << cfg.port << '\n';
      return EXIT_FAILURE;
    }
  } catch (const std::exception& ex) {
    std::cerr << ex.what() << '\n';
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
