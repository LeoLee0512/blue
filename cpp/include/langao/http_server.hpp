#pragma once

#include "langao/auth.hpp"
#include "langao/config.hpp"
#include "langao/db.hpp"
#include "langao/engine.hpp"
#include "langao/store.hpp"

namespace langao {

class HttpServer {
 public:
  HttpServer(Config cfg, Database& db, Store& store, AuthService& auth, Engine& engine);

  /** Blocking listen loop. Returns false if bind failed. */
  bool listen();

 private:
  Config cfg_;
  Database& db_;
  Store& store_;
  AuthService& auth_;
  Engine& engine_;
};

}  // namespace langao
