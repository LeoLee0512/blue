#include <cstdlib>
#include <iostream>

#include "langao/auth.hpp"
#include "langao/config.hpp"
#include "langao/db.hpp"
#include "langao/engine.hpp"
#include "langao/http_server.hpp"
#include "langao/store.hpp"
#include "langao/whitelist.hpp"

int main() {
  using namespace langao;

  const Config cfg = load_config_from_env();
  Database db(cfg.database_url);

  if (!cfg.database_url.empty() && !db.connected()) {
    std::cerr << "database connect failed: " << db.last_error() << '\n';
    // Continue for P0 static/health smoke without DB.
  } else if (db.connected()) {
    const auto schema = cfg.sql_root + "/0001_schema.sql";
    if (!db.exec_file(schema)) {
      std::cerr << "schema apply warning: " << db.last_error() << '\n';
    }
  } else {
    std::cerr << "DATABASE_URL unset — running without persistence (P0 shell)\n";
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
  return EXIT_SUCCESS;
}
