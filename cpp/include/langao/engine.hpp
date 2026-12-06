#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "langao/db.hpp"
#include "langao/secret_box.hpp"
#include "langao/types.hpp"

namespace langao {

struct AgentInput {
  std::string novel_id;
  std::string prompt;
  std::string intent;  // talk | write
  std::string view;    // current pane hint
};

struct AgentResult {
  bool ok{false};
  std::string error;
  std::string reply;
  NovelDetail detail;
  UsageDay today;
};

class Engine {
 public:
  Engine(Database& db, SecretBoxConfig secrets);

  /** P0: validates connection + packs system prompt; full tool loop lands in P2. */
  AgentResult run_agent(std::string_view user_id, const AgentInput& input);

  std::string tool_schema_json() const;

 private:
  Database& db_;
  SecretBoxConfig secrets_;
};

}  // namespace langao
