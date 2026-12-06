#include "langao/agent_stream.hpp"

#include <map>
#include <mutex>
#include <sstream>
#include <utility>

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include "langao/catalog.hpp"
#include "langao/errors.hpp"
#include "langao/graph.hpp"
#include "langao/utf8.hpp"

namespace langao {
namespace {

using nlohmann::json;

struct ToolAcc {
  std::string id;
  std::string name;
  std::string args;
};

bool is_mutating(std::string_view name) {
  return name == "write_chapter" || name == "set_outline" || name == "update_bible" || name == "save_character" ||
         name == "update_voice" || name == "update_ledger";
}

std::string scrub(std::string message, std::string_view secret) {
  if (!secret.empty() && message.find(secret) != std::string::npos) return "模型请求失败";
  return clip_text(message, 180);
}

bool emit_event(const std::function<bool(std::string_view)>& emit, AgentState state, const char* kind,
                const json& extra) {
  json frame = extra;
  frame["state"] = agent_state_name(state);
  frame["kind"] = kind;
  const std::string line = "data: " + frame.dump() + "\n\n";
  return emit(line);
}

std::string apply_staged_tool(const std::string& name, const json& args, StagedWrites& staged) {
  if (name == "write_chapter") {
    if (!args.contains("title") || !args["title"].is_string() || args["title"].get<std::string>().empty()) {
      return "缺少标题";
    }
    if (!args.contains("body") || !args["body"].is_string()) return "缺少正文";
    if (!args.contains("so_far") || !args["so_far"].is_string()) return "缺少 so_far";
    StagedChapter chapter;
    chapter.title = args["title"].get<std::string>();
    chapter.body = args["body"].get<std::string>();
    chapter.so_far = args["so_far"].get<std::string>();
    if (args.contains("fact") && args["fact"].is_string()) chapter.fact = args["fact"].get<std::string>();
    staged.chapter = std::move(chapter);
    return "已暂存，提交时写入";
  }
  if (name == "update_ledger") {
    if (!args.contains("ledger") || !args["ledger"].is_string()) return "缺少账本";
    staged.ledger = args["ledger"].get<std::string>();
    return "已暂存，提交时写入";
  }
  if (name == "save_character") {
    if (!args.contains("name") || !args["name"].is_string() || args["name"].get<std::string>().empty()) {
      return "缺少姓名";
    }
    StagedCharacter person;
    person.name = args["name"].get<std::string>();
    if (args.contains("role") && args["role"].is_string()) person.role = args["role"].get<std::string>();
    if (args.contains("bio") && args["bio"].is_string()) person.bio = args["bio"].get<std::string>();
    staged.characters.push_back(std::move(person));
    return "已暂存，提交时写入";
  }
  return "未实现";
}

struct StreamParse {
  std::string carry;
  std::string text;
  std::map<int, ToolAcc> tools;
  bool stop{false};
  bool client_gone{false};
  std::string protocol_error;
  std::function<bool(std::string_view)> on_token;
};

size_t curl_write(char* ptr, size_t size, size_t nmemb, void* userdata) {
  auto* parse = static_cast<StreamParse*>(userdata);
  const std::size_t n = size * nmemb;
  if (parse->stop) return 0;
  parse->carry.append(ptr, n);
  std::size_t pos = 0;
  while ((pos = parse->carry.find('\n')) != std::string::npos) {
    std::string line = parse->carry.substr(0, pos);
    parse->carry.erase(0, pos + 1);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    constexpr std::string_view prefix = "data:";
    if (!line.starts_with(prefix)) continue;
    std::string payload = line.substr(prefix.size());
    if (!payload.empty() && payload.front() == ' ') payload.erase(payload.begin());
    if (payload.empty() || payload == "[DONE]") continue;
    json event = json::parse(payload, nullptr, false);
    if (!event.is_discarded() && event.contains("error")) {
      parse->protocol_error = "模型请求失败";
      parse->stop = true;
      return 0;
    }
    if (event.is_discarded() || !event.contains("choices") || !event["choices"].is_array() ||
        event["choices"].empty()) {
      continue;
    }
    const auto& choice = event["choices"][0];
    if (!choice.contains("delta") || !choice["delta"].is_object()) continue;
    const auto& delta = choice["delta"];
    if (delta.contains("content") && delta["content"].is_string()) {
      const std::string chunk = delta["content"].get<std::string>();
      parse->text += chunk;
      if (parse->on_token && !chunk.empty() && !parse->on_token(chunk)) {
        parse->client_gone = true;
        parse->stop = true;
        return 0;
      }
    }
    if (delta.contains("tool_calls") && delta["tool_calls"].is_array()) {
      for (const auto& call : delta["tool_calls"]) {
        if (!call.is_object()) continue;
        const int index = call.value("index", 0);
        auto& acc = parse->tools[index];
        if (call.contains("id") && call["id"].is_string()) acc.id = call["id"].get<std::string>();
        if (call.contains("function") && call["function"].is_object()) {
          const auto& fn = call["function"];
          if (fn.contains("name") && fn["name"].is_string()) acc.name += fn["name"].get<std::string>();
          if (fn.contains("arguments") && fn["arguments"].is_string()) acc.args += fn["arguments"].get<std::string>();
        }
      }
    }
  }
  return n;
}

bool post_stream(const std::string& url, const std::string& api_key, const std::string& body, StreamParse& parse,
                 std::string& error) {
  static std::once_flag curl_once;
  std::call_once(curl_once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
  CURL* curl = curl_easy_init();
  if (!curl) {
    error = "模型请求失败";
    return false;
  }
  struct Slist {
    curl_slist* list{nullptr};
    ~Slist() {
      if (list) curl_slist_free_all(list);
    }
  } headers;
  headers.list = curl_slist_append(headers.list, "Content-Type: application/json");
  headers.list = curl_slist_append(headers.list, "Accept: text/event-stream");
  const std::string auth = "Authorization: Bearer " + api_key;
  headers.list = curl_slist_append(headers.list, auth.c_str());

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_POST, 1L);
  curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers.list);
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 120L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &parse);
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");

  const CURLcode code = curl_easy_perform(curl);
  long status = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_cleanup(curl);
  if (!parse.protocol_error.empty()) {
    error = parse.protocol_error;
    return false;
  }
  if (parse.client_gone) return false;
  if (code != CURLE_OK) {
    error = scrub(curl_easy_strerror(code), api_key);
    return false;
  }
  if (status >= 400 || status == 0) {
    error = "模型请求失败";
    return false;
  }
  return true;
}

std::string context_block(const NovelDetail& detail) {
  std::ostringstream ss;
  ss << "书名：" << detail.novel.title << "\n";
  if (!detail.novel.so_far.empty()) ss << "进度：\n" << clip_text(detail.novel.so_far, 800) << "\n";
  if (!detail.novel.ledger.empty()) ss << "账本：\n" << clip_text(detail.novel.ledger, 1200) << "\n";
  if (!detail.characters.empty()) {
    ss << "人物：";
    for (std::size_t i = 0; i < detail.characters.size(); ++i) {
      if (i) ss << "、";
      ss << detail.characters[i].name;
    }
    ss << "\n";
  }
  if (!detail.chapters.empty()) {
    const auto& last = detail.chapters.back();
    ss << "上一章《" << last.title << "》\n" << clip_text(last.body, 1500) << "\n";
  }
  return ss.str();
}

}  // namespace

void stream_agent(Store& store, std::string tool_schema, std::string_view user_id, const AgentInput& input,
                  const std::function<bool(std::string_view)>& emit) {
  AgentMachine machine;
  std::string secret;
  auto fail = [&](std::string message) {
    machine = agent_step(machine, AgentSignal::Fail, false, false);
    emit_event(emit, machine.state, "error", {{"text", scrub(std::move(message), secret)}});
  };

  std::optional<NovelDetail> detail;
  try {
    detail = store.read_detail(user_id, input.novel_id);
  } catch (const AppError& err) {
    fail(err.what());
    return;
  }
  if (!detail) {
    fail("找不到这部作品");
    return;
  }

  machine = agent_step(machine, AgentSignal::Pack, false, false);
  if (!emit_event(emit, machine.state, "status", json::object())) return;

  ModelDoor door;
  try {
    door = store.open_model(user_id);
  } catch (const AppError& err) {
    fail(err.what());
    return;
  }
  secret = door.api_key;
  if (!door.ok) {
    fail(door.error.empty() ? "还没有连接模型" : door.error);
    return;
  }

  const bool talk = input.intent != "write";
  machine = agent_step(machine, AgentSignal::OpenStream, talk, false);
  if (machine.state != AgentState::Streaming) {
    fail("自动机拒绝开流");
    return;
  }
  if (!emit_event(emit, machine.state, "status", json::object())) return;

  json tools = json::parse(tool_schema, nullptr, false);
  if (tools.is_discarded()) tools = json::array();
  json messages = json::array();
  messages.push_back({{"role", "system"},
                      {"content", stable_system_prompt() + "\n\n" + context_block(*detail) +
                                      (talk ? "\n这一轮只讨论，不要改稿。" : "\n这一轮可以落稿。")}});
  messages.push_back({{"role", "user"}, {"content", input.prompt.empty() ? "继续" : input.prompt}});

  StagedWrites staged;
  std::string reply;
  for (int http_round = 0; http_round < 4 && machine.state == AgentState::Streaming; ++http_round) {
    json body = {{"model", door.model}, {"stream", true}, {"messages", messages}, {"tools", tools}};
    const std::string payload = body.dump();
    StreamParse parse;
    parse.on_token = [&](std::string_view chunk) {
      machine = agent_step(machine, AgentSignal::Token, talk, false);
      if (machine.state != AgentState::Streaming) {
        emit_event(emit, machine.state, "error", {{"text", "自动机拒绝文本"}});
        return false;
      }
      reply.append(chunk);
      return emit_event(emit, machine.state, "token", {{"text", std::string(chunk)}});
    };
    std::string error;
    if (!post_stream(door.url, door.api_key, payload, parse, error)) {
      if (parse.client_gone) return;
      fail(error.empty() ? "模型请求失败" : error);
      return;
    }
    const std::string& round_text = parse.text;

    bool entered_gate = false;
    json assistant_calls = json::array();
    json tool_messages = json::array();
    int call_n = 0;
    for (const auto& [index, acc] : parse.tools) {
      (void)index;
      const std::string call_id = acc.id.empty() ? "call_" + std::to_string(call_n++) : acc.id;
      const bool mutating = is_mutating(acc.name);
      machine = agent_step(machine, AgentSignal::NeedTool, talk, mutating);
      if (machine.state == AgentState::Failed) {
        emit_event(emit, machine.state, "error", {{"text", "工具轮数已用完"}});
        return;
      }
      std::string result;
      if (machine.state == AgentState::ToolGate) {
        json args = json::parse(acc.args.empty() ? "{}" : acc.args, nullptr, false);
        if (args.is_discarded() || !args.is_object()) {
          result = "参数不是 JSON";
        } else {
          try {
            result = apply_staged_tool(acc.name, args, staged);
          } catch (const std::exception&) {
            result = "参数打不开";
          }
        }
        machine = agent_step(machine, AgentSignal::ToolDone, talk, false);
        entered_gate = true;
        if (!emit_event(emit, machine.state, "tool", {{"name", acc.name}, {"text", result}})) return;
      } else {
        result = "只聊模式，这一步没有改稿";
        if (!emit_event(emit, machine.state, "blocked", {{"name", acc.name}, {"text", result}})) return;
      }
      assistant_calls.push_back({{"id", call_id},
                                 {"type", "function"},
                                 {"function", {{"name", acc.name}, {"arguments", acc.args.empty() ? "{}" : acc.args}}}});
      tool_messages.push_back({{"role", "tool"}, {"tool_call_id", call_id}, {"content", result}});
      if (machine.state != AgentState::Streaming) {
        fail("自动机卡在工具门");
        return;
      }
    }

    if (!entered_gate || machine.rounds >= 3) break;
    json assistant = {{"role", "assistant"}, {"content", round_text.empty() ? json(nullptr) : json(round_text)}};
    if (!assistant_calls.empty()) assistant["tool_calls"] = std::move(assistant_calls);
    messages.push_back(std::move(assistant));
    for (auto& message : tool_messages) messages.push_back(std::move(message));
  }

  if (machine.state != AgentState::Streaming) {
    fail("自动机不在可提交状态");
    return;
  }
  machine = agent_step(machine, AgentSignal::Stop, talk, false);
  if (!emit_event(emit, machine.state, "status", json::object())) return;

  bool committed = false;
  try {
    committed = store.commit_staged(user_id, input.novel_id, staged);
  } catch (const AppError& err) {
    machine = agent_step(machine, AgentSignal::CommitErr, talk, false);
    emit_event(emit, machine.state, "error", {{"text", std::string(err.what())}});
    return;
  }
  if (!committed) {
    machine = agent_step(machine, AgentSignal::CommitErr, talk, false);
    emit_event(emit, machine.state, "error", {{"text", "没有写入"}});
    return;
  }

  json hits = json::array();
  try {
    for (const auto& hit : store.check_continuity(user_id, input.novel_id, "", "")) {
      hits.push_back({{"kind", hit.kind}, {"detail", hit.detail}});
    }
  } catch (const AppError&) {
    hits = json::array();
  }

  machine = agent_step(machine, AgentSignal::CommitOk, talk, false);
  emit_event(emit, machine.state, "commit", {{"text", reply}, {"continuity", hits}});
}

}  // namespace langao
