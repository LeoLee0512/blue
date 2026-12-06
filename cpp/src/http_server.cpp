#include "langao/http_server.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include "httplib.h"

#include <nlohmann/json.hpp>

#include "langao/catalog.hpp"
#include "langao/whitelist.hpp"

namespace langao {
namespace {

using nlohmann::json;

std::string read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

json novel_json(const Novel& n) {
  return {{"id", n.id},
          {"title", n.title},
          {"genre", n.genre},
          {"logline", n.logline},
          {"premise", n.premise},
          {"styleNotes", n.style_notes},
          {"soFar", n.so_far},
          {"ledger", n.ledger},
          {"commentary", n.commentary},
          {"updatedAt", n.updated_at}};
}

json settings_json(const Settings& s) {
  json conn = {{"state", s.connection.state},
               {"entryId", s.connection.entry_id},
               {"familyId", s.connection.family_id},
               {"modelId", s.connection.model_id},
               {"legacy", nullptr}};
  if (s.connection.legacy_host) {
    conn["legacy"] = {{"host", *s.connection.legacy_host},
                      {"model", s.connection.legacy_model.value_or("")}};
  }
  return {{"provider", s.provider},
          {"baseUrl", s.base_url},
          {"model", s.model},
          {"hasKey", s.has_key},
          {"usable", s.usable},
          {"connection", conn},
          {"keyMask", s.key_mask},
          {"skills", s.skills},
          {"plugins", s.plugins},
          {"wild", s.wild},
          {"web", s.web},
          {"thinking", s.thinking},
          {"contextUsed", s.context_used}};
}

bool require_user(const httplib::Request& req, AuthService& auth, const Config& cfg, SessionUser& out) {
  if (!cfg.auth_enabled) {
    out = auth.ensure_dev_user();
    return true;
  }
  const auto it = req.headers.find("Cookie");
  if (it == req.headers.end()) return false;
  return auth.verify_session_cookie(it->second, out);
}

}  // namespace

HttpServer::HttpServer(Config cfg, Database& db, Store& store, AuthService& auth, Engine& engine)
    : cfg_(std::move(cfg)), db_(db), store_(store), auth_(auth), engine_(engine) {}

bool HttpServer::listen() {
  httplib::Server svr;

  svr.Get("/health", [this](const httplib::Request&, httplib::Response& res) {
    json body = {{"ok", true},
                 {"product", "蓝稿"},
                 {"runtime", "c++20"},
                 {"db", db_.connected()},
                 {"models", listed_model_count()},
                 {"phase", "P0"}};
    res.set_content(body.dump(), "application/json; charset=utf-8");
  });

  svr.Get("/api/v1/meta", [](const httplib::Request&, httplib::Response& res) {
    json body = {{"genres", genres()},
                 {"skills", json::array()},
                 {"plugins", json::array()},
                 {"families", json::array()},
                 {"modelCount", listed_model_count()},
                 {"systemPromptBytes", stable_system_prompt().size()}};
    for (const auto& s : skills()) {
      body["skills"].push_back({{"id", s.id}, {"name", s.name}, {"blurb", s.blurb}});
    }
    for (const auto& p : plugins()) {
      body["plugins"].push_back({{"id", p.id}, {"name", p.name}, {"blurb", p.blurb}});
    }
    for (const auto& f : provider_families()) {
      body["families"].push_back({{"id", f.id}, {"displayName", f.display_name}});
    }
    res.set_content(body.dump(), "application/json; charset=utf-8");
  });

  svr.Get("/api/v1/bootstrap", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) {
      res.status = 401;
      res.set_content(R"({"ok":false,"error":"未登录"})", "application/json; charset=utf-8");
      return;
    }
    const auto account = store_.read_account(user.id);
    json novels = json::array();
    for (const auto& n : account.novels) novels.push_back(novel_json(n));
    json body = {{"ok", true},
                 {"account",
                  {{"novels", novels},
                   {"settings", settings_json(account.settings)},
                   {"voice",
                    {{"portrait", account.voice.portrait},
                     {"touch", account.voice.touch},
                     {"preference", account.voice.preference}}},
                   {"sources", json::array()},
                   {"usage", json::array()}}}};
    res.set_content(body.dump(), "application/json; charset=utf-8");
  });

  svr.Post("/api/v1/novels", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) {
      res.status = 401;
      res.set_content(R"({"ok":false,"error":"未登录"})", "application/json; charset=utf-8");
      return;
    }
    json input = json::parse(req.body.empty() ? "{}" : req.body, nullptr, false);
    if (input.is_discarded()) {
      res.status = 400;
      res.set_content(R"({"ok":false,"error":"无效 JSON"})", "application/json; charset=utf-8");
      return;
    }
    const std::string title = input.value("title", "未命名");
    const std::string genre = input.value("genre", "文学");
    const std::string logline = input.value("logline", "");
    const auto novel = store_.create_novel(user.id, title, genre, logline);
    json body = {{"ok", true}, {"novel", novel_json(novel)}};
    res.set_content(body.dump(), "application/json; charset=utf-8");
  });

  svr.Get(R"(/api/v1/novels/([^/]+))", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) {
      res.status = 401;
      res.set_content(R"({"ok":false,"error":"未登录"})", "application/json; charset=utf-8");
      return;
    }
    const std::string novel_id = req.matches[1];
    auto detail = store_.read_detail(user.id, novel_id);
    if (!detail) {
      json body = {{"ok", true}, {"detail", nullptr}};
      res.set_content(body.dump(), "application/json; charset=utf-8");
      return;
    }
    json body = {{"ok", true},
                 {"detail",
                  {{"novel", novel_json(detail->novel)},
                   {"outline", json::array()},
                   {"chapters", json::array()},
                   {"characters", json::array()},
                   {"messages", json::array()}}}};
    for (const auto& node : detail->outline) {
      body["detail"]["outline"].push_back({{"id", node.id},
                                           {"parentId", node.parent_id ? json(*node.parent_id) : json(nullptr)},
                                           {"kind", to_string(node.kind)},
                                           {"title", node.title},
                                           {"summary", node.summary},
                                           {"sortOrder", node.sort_order},
                                           {"status", node.status}});
    }
    for (const auto& ch : detail->chapters) {
      body["detail"]["chapters"].push_back({{"id", ch.id},
                                            {"nodeId", ch.node_id ? json(*ch.node_id) : json(nullptr)},
                                            {"title", ch.title},
                                            {"body", ch.body},
                                            {"fact", ch.fact},
                                            {"sortOrder", ch.sort_order},
                                            {"updatedAt", ch.updated_at}});
    }
    for (const auto& person : detail->characters) {
      body["detail"]["characters"].push_back(
          {{"id", person.id}, {"name", person.name}, {"role", person.role}, {"bio", person.bio}});
    }
    res.set_content(body.dump(), "application/json; charset=utf-8");
  });

  svr.Post(R"(/api/v1/novels/([^/]+)/agent)", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) {
      res.status = 401;
      res.set_content(R"({"ok":false,"error":"未登录"})", "application/json; charset=utf-8");
      return;
    }
    json input = json::parse(req.body.empty() ? "{}" : req.body, nullptr, false);
    AgentInput agent_input;
    agent_input.novel_id = req.matches[1];
    agent_input.prompt = input.is_discarded() ? "" : input.value("prompt", "");
    agent_input.intent = input.is_discarded() ? "talk" : input.value("intent", "talk");
    agent_input.view = input.is_discarded() ? "agent" : input.value("view", "agent");
    const auto result = engine_.run_agent(user.id, agent_input);
    if (!result.ok) {
      json body = {{"ok", false}, {"error", result.error}};
      res.set_content(body.dump(), "application/json; charset=utf-8");
      return;
    }
    json body = {{"ok", true}, {"reply", result.reply}};
    res.set_content(body.dump(), "application/json; charset=utf-8");
  });

  const std::filesystem::path web_root = cfg_.web_root;
  svr.Get("/", [web_root](const httplib::Request&, httplib::Response& res) {
    const auto html = read_file(web_root / "index.html");
    if (html.empty()) {
      res.status = 404;
      res.set_content("missing web/index.html", "text/plain");
      return;
    }
    res.set_content(html, "text/html; charset=utf-8");
  });

  svr.Get(R"(/assets/(.*))", [web_root](const httplib::Request& req, httplib::Response& res) {
    const std::filesystem::path assets_root = (web_root / "assets").lexically_normal();
    const std::filesystem::path relative = std::filesystem::path(req.matches[1].str()).lexically_normal();
    if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
      res.status = 404;
      return;
    }
    const std::filesystem::path file = (assets_root / relative).lexically_normal();
    const auto file_str = file.generic_string();
    const auto root_str = assets_root.generic_string();
    if (file_str != root_str && !file_str.starts_with(root_str + "/")) {
      res.status = 404;
      return;
    }
    if (!std::filesystem::is_regular_file(file)) {
      res.status = 404;
      return;
    }
    const auto body = read_file(file);
    if (body.empty()) {
      res.status = 404;
      return;
    }
    const auto ext = file.extension().string();
    const char* type = "application/octet-stream";
    if (ext == ".css") type = "text/css; charset=utf-8";
    else if (ext == ".js") type = "application/javascript; charset=utf-8";
    else if (ext == ".svg") type = "image/svg+xml";
    res.set_content(body, type);
  });

  std::cout << "蓝稿 C++ server on http://" << cfg_.host << ':' << cfg_.port << '\n';
  return svr.listen(cfg_.host.c_str(), cfg_.port);
}

}  // namespace langao
