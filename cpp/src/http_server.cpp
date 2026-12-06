#include "langao/http_server.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>

#include "httplib.h"

#include <nlohmann/json.hpp>

#include "langao/agent_stream.hpp"
#include "langao/api_routes.hpp"
#include "langao/billing.hpp"
#include "langao/catalog.hpp"
#include "langao/errors.hpp"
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

json account_json(const AccountSnapshot& account) {
  json novels = json::array();
  for (const auto& n : account.novels) novels.push_back(novel_json(n));
  json sources = json::array();
  for (const auto& s : account.sources) {
    sources.push_back(
        {{"id", s.id}, {"kind", s.kind}, {"title", s.title}, {"createdAt", s.created_at}});
  }
  json usage = json::array();
  for (const auto& u : account.usage) {
    usage.push_back(
        {{"day", u.day}, {"tokens", u.tokens}, {"userChars", u.user_chars}, {"aiChars", u.ai_chars}});
  }
  return {{"novels", novels},
          {"seat",
           {{"id", account.seat.id},
            {"untilUnix", account.seat.until_unix},
            {"novelLimit", account.seat.novel_limit},
            {"learn", account.seat.learn},
            {"repeatReview", account.seat.repeat_review}}},
          {"settings", settings_json(account.settings)},
          {"voice",
           {{"portrait", account.voice.portrait},
            {"touch", account.voice.touch},
            {"preference", account.voice.preference}}},
          {"sources", sources},
          {"usage", usage}};
}

json detail_json(const NovelDetail& detail) {
  json body = {{"novel", novel_json(detail.novel)},
               {"outline", json::array()},
               {"chapters", json::array()},
               {"characters", json::array()},
               {"messages", json::array()}};
  for (const auto& node : detail.outline) {
    body["outline"].push_back({{"id", node.id},
                               {"parentId", node.parent_id ? json(*node.parent_id) : json(nullptr)},
                               {"kind", to_string(node.kind)},
                               {"title", node.title},
                               {"summary", node.summary},
                               {"sortOrder", node.sort_order},
                               {"status", node.status}});
  }
  for (const auto& ch : detail.chapters) {
    body["chapters"].push_back({{"id", ch.id},
                                {"nodeId", ch.node_id ? json(*ch.node_id) : json(nullptr)},
                                {"title", ch.title},
                                {"body", ch.body},
                                {"fact", ch.fact},
                                {"sortOrder", ch.sort_order},
                                {"updatedAt", ch.updated_at}});
  }
  for (const auto& person : detail.characters) {
    body["characters"].push_back(
        {{"id", person.id}, {"name", person.name}, {"role", person.role}, {"bio", person.bio}});
  }
  for (const auto& msg : detail.messages) {
    body["messages"].push_back({{"id", msg.id},
                                {"role", msg.role},
                                {"content", msg.content},
                                {"toolName", msg.tool_name ? json(*msg.tool_name) : json(nullptr)},
                                {"createdAt", msg.created_at}});
  }
  return body;
}

void set_json(httplib::Response& res, int status, const json& body) {
  res.status = status;
  res.set_content(body.dump(), "application/json; charset=utf-8");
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

std::optional<std::string> json_string(const json& input, const char* key) {
  if (!input.contains(key) || input[key].is_null()) return std::nullopt;
  if (!input[key].is_string()) throw AppError("字段类型不对");
  return input[key].get<std::string>();
}

std::string header_value(const httplib::Request& req, std::string_view name) {
  for (const auto& [key, value] : req.headers) {
    if (key.size() != name.size()) continue;
    bool same = true;
    for (std::size_t i = 0; i < key.size(); ++i) {
      if (std::tolower(static_cast<unsigned char>(key[i])) !=
          std::tolower(static_cast<unsigned char>(name[i]))) {
        same = false;
        break;
      }
    }
    if (same) return value;
  }
  return {};
}

json offer_json(const Offer& offer) {
  return {{"sku", offer.sku},
          {"title", offer.title},
          {"detail", offer.detail},
          {"amountFen", offer.amount_fen},
          {"days", offer.days}};
}

json seat_json(const Seat& seat) {
  return {{"id", seat.id},
          {"untilUnix", seat.until_unix},
          {"novelLimit", seat.novel_limit},
          {"learn", seat.learn},
          {"repeatReview", seat.repeat_review}};
}

json parse_body(const httplib::Request& req, bool& ok) {
  ok = true;
  if (req.body.empty()) return json::object();
  json input = json::parse(req.body, nullptr, false);
  if (input.is_discarded()) {
    ok = false;
    return {};
  }
  return input;
}

void handle_app_error(httplib::Response& res, const AppError& err) {
  if (err.code() == kAccountGone) {
    set_json(res, 401, {{"ok", false}, {"error", err.what()}, {"code", kAccountGone}});
    return;
  }
  set_json(res, 400, {{"ok", false}, {"error", err.what()}, {"code", err.code()}});
}

}  // namespace

HttpServer::HttpServer(Config cfg, Database& db, Store& store, AuthService& auth, Engine& engine)
    : cfg_(std::move(cfg)), db_(db), store_(store), auth_(auth), engine_(engine) {}

bool HttpServer::listen() {
  httplib::Server svr;
  // Shared PGconn is mutexed; keep the worker pool modest to avoid long lock waits.
  svr.new_task_queue = [] { return new httplib::ThreadPool(4); };

  svr.Get("/health", [this](const httplib::Request&, httplib::Response& res) {
    set_json(res, 200,
             {{"ok", true},
              {"product", "蓝稿"},
              {"runtime", "c++20"},
              {"db", db_.connected()},
              {"models", listed_model_count()},
              {"phase", "P2"},
              {"routesDoc", "langao/api_routes.hpp"}});
  });

  svr.Get("/api/v1/meta", [](const httplib::Request&, httplib::Response& res) {
    json body = {{"genres", genres()},
                 {"skills", json::array()},
                 {"plugins", json::array()},
                 {"families", json::array()},
                 {"modelCount", listed_model_count()},
                 {"systemPromptBytes", stable_system_prompt().size()},
                 {"deleteAccountConfirm", kDeleteAccountConfirm},
                 {"offers", json::array()}};
    for (const auto& offer : offers()) body["offers"].push_back(offer_json(offer));
    for (const auto& s : skills()) {
      body["skills"].push_back({{"id", s.id}, {"name", s.name}, {"blurb", s.blurb}});
    }
    for (const auto& p : plugins()) {
      body["plugins"].push_back({{"id", p.id}, {"name", p.name}, {"blurb", p.blurb}});
    }
    for (const auto& f : provider_families()) {
      body["families"].push_back({{"id", f.id}, {"displayName", f.display_name}});
    }
    set_json(res, 200, body);
  });

  svr.Get("/api/v1/billing/offers", [](const httplib::Request&, httplib::Response& res) {
    json rows = json::array();
    for (const auto& offer : offers()) rows.push_back(offer_json(offer));
    set_json(res, 200, {{"ok", true}, {"currency", "CNY"}, {"offers", rows}});
  });

  svr.Get("/api/v1/billing/seat", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    try {
      set_json(res, 200, {{"ok", true}, {"seat", seat_json(store_.read_seat(user.id))}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    }
  });

  svr.Post("/api/v1/billing/orders", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    if (cfg_.auth_enabled && !db_.connected()) {
      return set_json(res, 503, {{"ok", false}, {"error", "数据库未连接"}});
    }
    bool ok = false;
    const auto input = parse_body(req, ok);
    if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
    try {
      const auto sku = json_string(input, "sku");
      if (!sku) return set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
      const auto order = store_.open_billing_order(user.id, *sku);
      set_json(res, 200,
               {{"ok", true},
                {"order",
                 {{"id", order.id},
                  {"sku", order.sku},
                  {"amountFen", order.amount_fen},
                  {"state", order.state},
                  {"payNote", "把这笔钱付给蓝稿之后，由收款方结账。浏览器不能把自己标成已付款。"}}}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  svr.Post(R"(/api/v1/billing/orders/([^/]+)/void)",
           [this](const httplib::Request& req, httplib::Response& res) {
             SessionUser user;
             if (!require_user(req, auth_, cfg_, user)) {
               return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
             }
             if (cfg_.auth_enabled && !db_.connected()) {
               return set_json(res, 503, {{"ok", false}, {"error", "数据库未连接"}});
             }
             try {
               if (!store_.void_billing_order(user.id, req.matches[1].str())) {
                 return set_json(res, 404, {{"ok", false}, {"error", "找不到这张未结的单"}});
               }
               set_json(res, 200, {{"ok", true}});
             } catch (const AppError& err) {
               handle_app_error(res, err);
             }
           });

  svr.Post(R"(/api/v1/billing/orders/([^/]+)/confirm)",
           [this](const httplib::Request& req, httplib::Response& res) {
             if (!billing_secret_matches(header_value(req, "x-langao-billing"), cfg_.billing_secret)) {
               return set_json(res, 401, {{"ok", false}, {"error", "不能结账"}});
             }
             try {
               const auto outcome = store_.confirm_billing_order(req.matches[1].str());
               set_json(res, 200,
                        {{"ok", true}, {"replay", outcome.replay}, {"seat", seat_json(outcome.seat)}});
             } catch (const AppError& err) {
               handle_app_error(res, err);
             }
           });

  svr.Post("/api/v1/auth/register", [this](const httplib::Request& req, httplib::Response& res) {
    bool ok = false;
    const auto input = parse_body(req, ok);
    if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
    try {
      const auto result = auth_.register_user(input.value("email", ""), input.value("password", ""),
                                              input.value("name", ""), input.value("adultConfirmed", false));
      if (!result.ok) return set_json(res, 400, {{"ok", false}, {"error", result.error}});
      res.set_header("Set-Cookie", auth_.set_cookie_header(result.session_token));
      set_json(res, 200,
               {{"ok", true},
                {"user",
                 {{"id", result.user.id},
                  {"email", result.user.email},
                  {"name", result.user.name},
                  {"emailVerified", result.user.email_verified}}}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  svr.Post("/api/v1/auth/login", [this](const httplib::Request& req, httplib::Response& res) {
    bool ok = false;
    const auto input = parse_body(req, ok);
    if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
    try {
      const auto result = auth_.login(input.value("email", ""), input.value("password", ""));
      if (!result.ok) return set_json(res, 401, {{"ok", false}, {"error", result.error}});
      res.set_header("Set-Cookie", auth_.set_cookie_header(result.session_token));
      set_json(res, 200,
               {{"ok", true},
                {"user",
                 {{"id", result.user.id},
                  {"email", result.user.email},
                  {"name", result.user.name},
                  {"emailVerified", result.user.email_verified}}}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  svr.Post("/api/v1/auth/logout", [this](const httplib::Request& req, httplib::Response& res) {
    if (const auto it = req.headers.find("Cookie"); it != req.headers.end()) {
      if (auto token = extract_cookie(it->second, kSessionCookie)) auth_.logout(*token);
    }
    res.set_header("Set-Cookie", auth_.set_cookie_header("", true));
    set_json(res, 200, {{"ok", true}});
  });

  svr.Get("/api/v1/auth/me", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) {
      return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    }
    set_json(res, 200,
             {{"ok", true},
              {"user",
               {{"id", user.id},
                {"email", user.email},
                {"name", user.name},
                {"emailVerified", user.email_verified}}}});
  });

  svr.Get("/api/v1/bootstrap", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) {
      return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    }
    try {
      set_json(res, 200, {{"ok", true}, {"account", account_json(store_.read_account(user.id))}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  auto require_db_mutate = [this](httplib::Response& res) {
    if (cfg_.auth_enabled && !db_.connected()) {
      set_json(res, 503, {{"ok", false}, {"error", "数据库未连接"}});
      return false;
    }
    return true;
  };

  svr.Post("/api/v1/novels", [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    if (!require_db_mutate(res)) return;
    bool ok = false;
    const auto input = parse_body(req, ok);
    if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
    try {
      const auto novel = store_.create_novel(user.id, input.value("title", ""), input.value("genre", "文学"),
                                             input.value("logline", ""));
      set_json(res, 200, {{"ok", true}, {"novel", novel_json(novel)}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  svr.Get(R"(/api/v1/novels/([^/]+))", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    try {
      auto detail = store_.read_detail(user.id, req.matches[1].str());
      if (!detail) return set_json(res, 200, {{"ok", true}, {"detail", nullptr}});
      set_json(res, 200, {{"ok", true}, {"detail", detail_json(*detail)}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  svr.Patch(R"(/api/v1/novels/([^/]+))", [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    if (!require_db_mutate(res)) return;
    bool ok = false;
    const auto input = parse_body(req, ok);
    if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
    try {
      NovelUpdate upd;
      upd.id = req.matches[1];
      upd.title = input.value("title", "");
      upd.genre = input.value("genre", "");
      upd.logline = input.value("logline", "");
      upd.premise = input.value("premise", "");
      upd.style_notes = input.value("styleNotes", "");
      upd.so_far = input.value("soFar", "");
      upd.ledger = input.value("ledger", "");
      auto novel = store_.update_novel(user.id, upd);
      set_json(res, 200, {{"ok", true}, {"novel", novel ? novel_json(*novel) : json(nullptr)}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  svr.Delete(R"(/api/v1/novels/([^/]+))", [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    if (!require_db_mutate(res)) return;
    try {
      if (!store_.delete_novel(user.id, req.matches[1].str())) {
        return set_json(res, 404, {{"ok", false}, {"error", "找不到这部作品"}});
      }
      set_json(res, 200, {{"ok", true}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  svr.Post(R"(/api/v1/novels/([^/]+)/outline)", [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    if (!require_db_mutate(res)) return;
    bool ok = false;
    const auto input = parse_body(req, ok);
    if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
    try {
      OutlineInput node;
      node.novel_id = req.matches[1];
      if (auto id = json_string(input, "id")) node.id = *id;
      if (auto parent = json_string(input, "parentId")) node.parent_id = *parent;
      node.kind = input.value("kind", "chapter");
      node.title = input.value("title", "");
      node.summary = input.value("summary", "");
      auto saved = store_.save_outline_node(user.id, node);
      if (!saved) return set_json(res, 404, {{"ok", false}, {"error", "找不到这部作品"}});
      set_json(res, 200,
               {{"ok", true},
                {"node",
                 {{"id", saved->id},
                  {"parentId", saved->parent_id ? json(*saved->parent_id) : json(nullptr)},
                  {"kind", to_string(saved->kind)},
                  {"title", saved->title},
                  {"summary", saved->summary},
                  {"sortOrder", saved->sort_order},
                  {"status", saved->status}}}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  svr.Delete(R"(/api/v1/novels/([^/]+)/outline/([^/]+))",
             [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
               SessionUser user;
               if (!require_user(req, auth_, cfg_, user)) {
                 return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
               }
               if (!require_db_mutate(res)) return;
               try {
                 if (!store_.delete_outline_node(user.id, req.matches[1].str(), req.matches[2].str())) {
                   return set_json(res, 404, {{"ok", false}, {"error", "找不到这个节点"}});
                 }
                 set_json(res, 200, {{"ok", true}});
               } catch (const AppError& err) {
                 handle_app_error(res, err);
               } catch (const json::exception&) {
                 set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
               }
             });

  svr.Post(R"(/api/v1/novels/([^/]+)/outline/template)",
           [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
             SessionUser user;
             if (!require_user(req, auth_, cfg_, user)) {
               return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
             }
             if (!require_db_mutate(res)) return;
             bool ok = false;
             const auto input = parse_body(req, ok);
             if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
             try {
               auto err = store_.apply_template(user.id, req.matches[1].str(), input.value("force", false));
               if (err) return set_json(res, 400, {{"ok", false}, {"error", *err}});
               set_json(res, 200, {{"ok", true}});
             } catch (const AppError& err) {
               handle_app_error(res, err);
             } catch (const json::exception&) {
               set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
             }
           });

  svr.Post(R"(/api/v1/novels/([^/]+)/chapters)", [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    if (!require_db_mutate(res)) return;
    bool ok = false;
    const auto input = parse_body(req, ok);
    if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
    try {
      ChapterInput ch;
      ch.novel_id = req.matches[1];
      if (auto id = json_string(input, "id")) ch.id = *id;
      ch.title = input.value("title", "");
      ch.body = input.value("body", "");
      if (auto node_id = json_string(input, "nodeId")) ch.node_id = *node_id;
      if (auto fact = json_string(input, "fact")) ch.fact = *fact;
      auto saved = store_.save_chapter(user.id, ch);
      if (!saved) return set_json(res, 404, {{"ok", false}, {"error", "找不到这部作品"}});
      json hits = json::array();
      try {
        for (const auto& hit : store_.check_continuity(user.id, ch.novel_id, "", "")) {
          hits.push_back({{"kind", hit.kind}, {"detail", hit.detail}});
        }
      } catch (const AppError&) {
        hits = json::array();
      }
      set_json(res, 200,
               {{"ok", true},
                {"chapter",
                 {{"id", saved->id},
                  {"nodeId", saved->node_id ? json(*saved->node_id) : json(nullptr)},
                  {"title", saved->title},
                  {"body", saved->body},
                  {"fact", saved->fact},
                  {"sortOrder", saved->sort_order},
                  {"updatedAt", saved->updated_at}}},
                {"continuity", hits}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
  });

  svr.Delete(R"(/api/v1/novels/([^/]+)/chapters/([^/]+))",
             [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
               SessionUser user;
               if (!require_user(req, auth_, cfg_, user)) {
                 return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
               }
               if (!require_db_mutate(res)) return;
               try {
                 if (!store_.delete_chapter(user.id, req.matches[1].str(), req.matches[2].str())) {
                   return set_json(res, 404, {{"ok", false}, {"error", "找不到这一章"}});
                 }
                 set_json(res, 200, {{"ok", true}});
               } catch (const AppError& err) {
                 handle_app_error(res, err);
               } catch (const json::exception&) {
                 set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
               }
             });

  svr.Post(R"(/api/v1/novels/([^/]+)/characters)",
           [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
             SessionUser user;
             if (!require_user(req, auth_, cfg_, user)) {
               return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
             }
             if (!require_db_mutate(res)) return;
             bool ok = false;
             const auto input = parse_body(req, ok);
             if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
             try {
               CharacterInput person;
               person.novel_id = req.matches[1];
               if (auto id = json_string(input, "id")) person.id = *id;
               person.name = input.value("name", "");
               person.role = input.value("role", "");
               person.bio = input.value("bio", "");
               auto saved = store_.save_character(user.id, person);
               if (!saved) return set_json(res, 404, {{"ok", false}, {"error", "找不到这部作品"}});
               set_json(res, 200,
                        {{"ok", true},
                         {"character",
                          {{"id", saved->id},
                           {"name", saved->name},
                           {"role", saved->role},
                           {"bio", saved->bio}}}});
             } catch (const AppError& err) {
               handle_app_error(res, err);
             } catch (const json::exception&) {
               set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
             }
           });

  svr.Delete(R"(/api/v1/novels/([^/]+)/characters/([^/]+))",
             [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
               SessionUser user;
               if (!require_user(req, auth_, cfg_, user)) {
                 return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
               }
               if (!require_db_mutate(res)) return;
               try {
                 if (!store_.delete_character(user.id, req.matches[1].str(), req.matches[2].str())) {
                   return set_json(res, 404, {{"ok", false}, {"error", "找不到这个人物"}});
                 }
                 set_json(res, 200, {{"ok", true}});
               } catch (const AppError& err) {
                 handle_app_error(res, err);
               } catch (const json::exception&) {
                 set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
               }
             });

  svr.Get(R"(/api/v1/novels/([^/]+)/chapters/([^/]+)/versions)",
          [this](const httplib::Request& req, httplib::Response& res) {
            SessionUser user;
            if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
            try {
              auto versions = store_.list_versions(user.id, req.matches[1].str(), req.matches[2].str());
              if (!versions) return set_json(res, 404, {{"ok", false}, {"error", "找不到这一章"}});
              json rows = json::array();
              for (const auto& version : *versions) {
                rows.push_back({{"id", version.id},
                                {"parentId", version.parent_id.empty() ? json(nullptr) : json(version.parent_id)},
                                {"title", version.title},
                                {"body", version.body},
                                {"fact", version.fact},
                                {"createdAt", version.created_at},
                                {"head", version.head}});
              }
              set_json(res, 200, {{"ok", true}, {"versions", rows}});
            } catch (const AppError& err) {
              handle_app_error(res, err);
            } catch (const json::exception&) {
              set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
            }
          });

  svr.Post(R"(/api/v1/novels/([^/]+)/chapters/([^/]+)/restore)",
           [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
             SessionUser user;
             if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
             if (!require_db_mutate(res)) return;
             bool ok = false;
             const auto input = parse_body(req, ok);
             if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
             try {
               const auto version_id = json_string(input, "versionId");
               if (!version_id || version_id->empty()) {
                 return set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
               }
               auto saved = store_.restore_chapter(user.id, req.matches[1].str(), req.matches[2].str(), *version_id);
               if (!saved) return set_json(res, 404, {{"ok", false}, {"error", "找不到这一章"}});
               set_json(res, 200,
                        {{"ok", true},
                         {"chapter",
                          {{"id", saved->id},
                           {"title", saved->title},
                           {"body", saved->body},
                           {"fact", saved->fact},
                           {"updatedAt", saved->updated_at}}}});
             } catch (const AppError& err) {
               handle_app_error(res, err);
             } catch (const json::exception&) {
               set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
             }
           });

  svr.Post(R"(/api/v1/novels/([^/]+)/continuity)",
           [this](const httplib::Request& req, httplib::Response& res) {
             SessionUser user;
             if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
             bool ok = false;
             const auto input = parse_body(req, ok);
             if (!ok) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
             try {
               const std::string title = input.value("title", "");
               const std::string body = input.value("body", "");
               json hits = json::array();
               for (const auto& hit : store_.check_continuity(user.id, req.matches[1].str(), title, body)) {
                 hits.push_back({{"kind", hit.kind}, {"detail", hit.detail}});
               }
               set_json(res, 200, {{"ok", true}, {"continuity", hits}});
             } catch (const AppError& err) {
               handle_app_error(res, err);
             } catch (const json::exception&) {
               set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
             }
           });

  svr.Post(R"(/api/v1/novels/([^/]+)/agent/stream)",
           [this, require_db_mutate](const httplib::Request& req, httplib::Response& res) {
             SessionUser user;
             if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
             if (!require_db_mutate(res)) return;
             bool ok = false;
             const auto input = parse_body(req, ok);
             if (!ok || !input.is_object()) return set_json(res, 400, {{"ok", false}, {"error", "无效 JSON"}});
             auto job = std::make_shared<AgentInput>();
             job->novel_id = req.matches[1];
             try {
               job->prompt = input.value("prompt", "");
               job->intent = input.value("intent", "talk");
               job->view = input.value("view", "agent");
             } catch (const json::exception&) {
               return set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
             }
             const std::string user_id = user.id;
             const std::string tools = engine_.tool_schema_json();
             res.set_header("Cache-Control", "no-cache");
             res.set_header("X-Accel-Buffering", "no");
             res.set_chunked_content_provider(
                 "text/event-stream", [this, job, user_id, tools](size_t, httplib::DataSink& sink) {
                   try {
                     stream_agent(store_, tools, user_id, *job, [&](std::string_view frame) {
                       if (!sink.write) return false;
                       return sink.write(frame.data(), frame.size());
                     });
                   } catch (const std::exception& err) {
                     const std::string line = std::string("data: {\"state\":\"Failed\",\"kind\":\"error\",\"text\":\"") +
                                              "写作中断\"}\n\n";
                     if (sink.write) sink.write(line.data(), line.size());
                     (void)err;
                   }
                   return false;
                 });
           });

  svr.Post(R"(/api/v1/novels/([^/]+)/agent)", [this](const httplib::Request& req, httplib::Response& res) {
    SessionUser user;
    if (!require_user(req, auth_, cfg_, user)) return set_json(res, 401, {{"ok", false}, {"error", "未登录"}});
    bool ok = false;
    const auto input = parse_body(req, ok);
    AgentInput agent_input;
    agent_input.novel_id = req.matches[1];
    agent_input.prompt = ok ? input.value("prompt", "") : "";
    agent_input.intent = ok ? input.value("intent", "talk") : "talk";
    agent_input.view = ok ? input.value("view", "agent") : "agent";
    try {
      const auto result = engine_.run_agent(user.id, agent_input);
      if (!result.ok) return set_json(res, 400, {{"ok", false}, {"error", result.error}});
      set_json(res, 200, {{"ok", true}, {"reply", result.reply}});
    } catch (const AppError& err) {
      handle_app_error(res, err);
    } catch (const json::exception&) {
      set_json(res, 400, {{"ok", false}, {"error", "字段类型不对"}});
    }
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
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(file, ec);
    if (ec || !std::filesystem::is_regular_file(st)) {
      res.status = 404;
      return;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
      res.status = 404;
      return;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const auto body = ss.str();
    const auto ext = file.extension().string();
    const char* type = "application/octet-stream";
    if (ext == ".css") type = "text/css; charset=utf-8";
    else if (ext == ".js") type = "application/javascript; charset=utf-8";
    else if (ext == ".svg") type = "image/svg+xml";
    res.set_content(body, type);
  });

  (void)routes::kBootstrap;
  std::cout << "蓝稿 C++ server on http://" << cfg_.host << ':' << cfg_.port << " (P1)\n";
  return svr.listen(cfg_.host.c_str(), cfg_.port);
}

}  // namespace langao
