#include "langao/engine.hpp"

#include <nlohmann/json.hpp>

#include "langao/catalog.hpp"
#include "langao/store.hpp"
#include "langao/whitelist.hpp"

namespace langao {
namespace {

nlohmann::json tool(const char* name, const char* description, nlohmann::json parameters) {
  return nlohmann::json{{"type", "function"},
                        {"function",
                         {{"name", name},
                          {"description", description},
                          {"parameters", std::move(parameters)}}}};
}

}  // namespace

Engine::Engine(Database& db, SecretBoxConfig secrets) : db_(db), secrets_(std::move(secrets)) {}

std::string Engine::tool_schema_json() const {
  using nlohmann::json;
  json tools = json::array();

  tools.push_back(tool(
      "update_bible", "更新这部小说的一句话、故事核和文风。只在用户要定调或改设定时调用。",
      {{"type", "object"},
       {"properties",
        {{"logline", {{"type", "string"}}},
         {"premise", {{"type", "string"}}},
         {"style_notes", {{"type", "string"}}}}}}));

  tools.push_back(tool(
      "set_outline", "用一份新大纲替换现有大纲。用户要求建大纲、重做结构时调用。父节点必须排在子节点前面。",
      {{"type", "object"},
       {"properties",
        {{"nodes",
          {{"type", "array"},
           {"items",
            {{"type", "object"},
             {"properties",
              {{"ref", {{"type", "string"}}},
               {"parent", {{"type", "string"}}},
               {"kind", {{"type", "string"}, {"enum", json::array({"volume", "chapter", "beat"})}}},
               {"title", {{"type", "string"}}},
               {"summary", {{"type", "string"}}}}},
             {"required", json::array({"ref", "kind", "title"})}}}}}}},
       {"required", json::array({"nodes"})}}));

  tools.push_back(tool(
      "write_chapter",
      "把一章正文写入稿库。同名章节会被覆盖。正文不要重复标题。so_far "
      "是覆盖后的全书进度。fact 是一两句以后不能改的事实；这一章已有事实就不要传。",
      {{"type", "object"},
       {"properties",
        {{"title", {{"type", "string"}}},
         {"body", {{"type", "string"}}},
         {"summary", {{"type", "string"}}},
         {"so_far", {{"type", "string"}}},
         {"fact", {{"type", "string"}}}}},
       {"required", json::array({"title", "body", "so_far"})}}));

  tools.push_back(tool("save_character", "新增或按姓名覆盖一个人物。",
                       {{"type", "object"},
                        {"properties",
                         {{"name", {{"type", "string"}}},
                          {"role", {{"type", "string"}}},
                          {"bio", {{"type", "string"}}}}},
                        {"required", json::array({"name"})}}));

  tools.push_back(tool("update_voice", "更新文风档案。在原档案上增补，传入合并后的全文。",
                       {{"type", "object"},
                        {"properties",
                         {{"portrait", {{"type", "string"}}},
                          {"touch", {{"type", "string"}}},
                          {"preference", {{"type", "string"}}}}}}));

  tools.push_back(tool("update_ledger", "覆盖手里的线，分三段：作者知道、未收的线、人物此刻。",
                       {{"type", "object"},
                        {"properties", {{"ledger", {{"type", "string"}}}}},
                        {"required", json::array({"ledger"})}}));

  tools.push_back(tool("search_web", "查询年代、地名、器物、习俗等事实。不要用来抄小说。",
                       {{"type", "object"},
                        {"properties", {{"query", {{"type", "string"}}}}},
                        {"required", json::array({"query"})}}));

  return tools.dump();
}

AgentResult Engine::run_agent(std::string_view user_id, const AgentInput& input) {
  AgentResult result;
  Store store(db_, secrets_);
  auto detail = store.read_detail(user_id, input.novel_id);
  if (!detail) {
    result.error = "找不到这部作品";
    return result;
  }
  result.detail = *detail;

  const auto account = store.read_account(user_id);
  if (account.settings.connection.state != "ok") {
    result.error = account.settings.connection.state == "unconfigured" ? "还没有连接模型"
                                                                      : std::string(kNotListed);
    return result;
  }

  // P0: contract surface only — full LLM tool loop arrives in P2.
  result.ok = true;
  result.reply =
      "蓝稿 C++ 引擎骨架已就绪。系统提示与工具契约已装载；完整三轮工具循环将在 P2 接通。"
      "当前人格：" +
      stable_system_prompt().substr(0, 24) + "…";
  (void)input;
  return result;
}

}  // namespace langao
