#include "langao/whitelist.hpp"

#include <cctype>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace langao {
namespace {

bool is_private_host(std::string host) {
  for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (!host.empty() && host.front() == '[' && host.back() == ']') {
    host = host.substr(1, host.size() - 2);
  }
  if (host == "localhost" || host.ends_with(".local") || host.ends_with(".internal")) return true;
  if (host == "metadata.google.internal" || host == "169.254.169.254") return true;

  std::smatch m;
  static const std::regex ipv4(R"(^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$)");
  if (!std::regex_match(host, m, ipv4)) return false;
  int a = std::stoi(m[1]);
  int b = std::stoi(m[2]);
  int c = std::stoi(m[3]);
  int d = std::stoi(m[4]);
  if (a > 255 || b > 255 || c > 255 || d > 255) return true;
  if (a == 10 || a == 127 || a == 0) return true;
  if (a == 169 && b == 254) return true;
  if (a == 172 && b >= 16 && b <= 31) return true;
  if (a == 192 && b == 168) return true;
  if (a == 100 && b >= 64 && b <= 127) return true;
  return false;
}

struct UrlParts {
  std::string scheme;
  std::string host;
  std::string port;
  std::string path;
  std::string userinfo;
  std::string query;
  std::string fragment;
};

std::optional<UrlParts> parse_url(std::string_view raw) {
  static const std::regex re(
      R"(^(https?):\/\/(?:([^\/?#@]+)@)?([^\/?#:]+)(?::(\d+))?([^?#]*)?(?:\?([^#]*))?(?:#(.*))?$)",
      std::regex::icase);
  std::smatch m;
  const std::string s{raw};
  if (!std::regex_match(s, m, re)) return std::nullopt;
  UrlParts u;
  u.scheme = m[1];
  for (char& c : u.scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  u.userinfo = m[2];
  u.host = m[3];
  for (char& c : u.host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  u.port = m[4];
  u.path = m[5].matched ? m[5].str() : "";
  u.query = m[6];
  u.fragment = m[7];
  return u;
}

}  // namespace

const std::vector<ProviderFamily>& provider_families() {
  static const std::vector<ProviderFamily> families = {
      {"deepseek", "DeepSeek（深度求索）", false, {{"求索对话DeepSeek Chat", "Beijing-DeepseekChat-202404280016", "附件2·152"}}, "2026-11-03", "", true},
      {"bailian", "阿里云百炼（千问）", true, {{"通义千问大模型", "ZheJiang-TongYiQianWen-20230901", "附件1·11"}}, "2026-11-03", "", false},
      {"ark", "火山方舟（豆包）", true, {{"云雀大模型", "Beijing-YunQue-20230821", "附件1·3"}}, "2026-11-03", "", false},
      {"zhipu", "智谱", false, {{"智谱清言（ChatGLM）", "Beijing-ChatGLM-20230821", "附件1·2"}}, "2026-11-03", "", false},
      {"kimi", "Kimi（月之暗面）", false, {{"Moonshot", "Beijing-MoonShot-20231016", "附件1·16"}}, "2026-11-03", "", false},
      {"minimax", "MiniMax", false, {{"MiniMax", "Shanghai-MiniMax-202505230046", "附件6·422"}}, "2026-11-03", "", false},
      {"xfyun", "讯飞星火", false, {{"星火认知大模型", "Anhui-XingHuoRenZhiDaMoXing-20230823", "附件1·9"}}, "2026-11-03", "填控制台里的 APIPassword", false},
      {"stepfun", "阶跃星辰", false, {{"阶跃", "Shanghai-JieYue-20231106", "附件1·35"}}, "2026-11-03", "", false},
  };
  return families;
}

const std::vector<WhitelistEntry>& model_whitelist() {
  static const std::vector<WhitelistEntry> list = {
      {"deepseek", "deepseek", "DeepSeek", "https://api.deepseek.com", {"deepseek-flash", "deepseek-v4-pro"}},
      {"bailian", "bailian", "阿里云百炼（千问）", "https://dashscope.aliyuncs.com/compatible-mode/v1",
       {"qwen3.8-max", "qwen3.8-flash", "qwen3.7-plus", "qwen3.7-flash"}},
      {"ark",
       "ark",
       "火山方舟（豆包）",
       "https://ark.cn-beijing.volces.com/api/v3",
       {"doubao-seed-2-1-pro-260915", "doubao-seed-2-1-lite-260915", "doubao-seed-2-1-turbo-260628",
        "doubao-seed-2-1-pro-260628", "doubao-seed-2-0-lite-260428", "doubao-seed-2-0-mini-260428"}},
      {"zhipu",
       "zhipu",
       "智谱",
       "https://open.bigmodel.cn/api/paas/v4",
       {"glm-5.3", "glm-5.2", "glm-5.1", "glm-5-turbo", "glm-5", "glm-4.7", "glm-4.7-flash", "glm-4.7-flashx",
        "glm-4.6", "glm-4.5-air", "glm-4.5-airx", "glm-4.5-flash", "glm-4-flash-250414", "glm-4-flashx-250414"}},
      {"kimi", "kimi", "Kimi（月之暗面）", "https://api.moonshot.cn/v1", {"kimi-k3.1-pro", "kimi-k3.1-pro-highspeed", "kimi-k3"}},
      {"minimax", "minimax", "MiniMax", "https://api.minimax.cn/v1", {"MiniMax-M3.1-Flash", "MiniMax-M3"}},
      {"xfyun", "xfyun", "讯飞星火", "https://spark-api-open.xf-yun.com/v1", {"4.0Ultra", "generalv3", "pro-128k", "lite"}},
      {"xfyun-x2", "xfyun", "讯飞星火 X2", "https://spark-api-open.xf-yun.com/x2", {"spark-x"}},
      {"xfyun-x15", "xfyun", "讯飞星火 X1.5", "https://spark-api-open.xf-yun.com/v2", {"spark-x"}},
      {"stepfun",
       "stepfun",
       "阶跃星辰",
       "https://api.stepfun.com/v1",
       {"step-5-preview", "step-3.7-flash", "step-3.5-flash", "step-3.5-flash-2603"}},
  };
  return list;
}

std::optional<std::string> normalize_base(std::string_view raw) {
  auto parsed = parse_url(raw);
  if (!parsed) return std::nullopt;
  if (parsed->scheme != "https" || !parsed->userinfo.empty() || !parsed->port.empty() ||
      !parsed->query.empty() || !parsed->fragment.empty()) {
    return std::nullopt;
  }
  std::string path = parsed->path;
  while (!path.empty() && path.back() == '/') path.pop_back();
  constexpr std::string_view suffix = "/chat/completions";
  if (path.size() >= suffix.size() && path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0) {
    path.resize(path.size() - suffix.size());
  }
  return "https://" + parsed->host + path;
}

const WhitelistEntry* find_whitelisted(std::string_view base_url, std::string_view model) {
  auto base = normalize_base(base_url);
  if (!base) return nullptr;
  const std::string m{model};
  // trim
  const auto begin = m.find_first_not_of(" \t\n\r");
  if (begin == std::string::npos) return nullptr;
  const auto end = m.find_last_not_of(" \t\n\r");
  const std::string trimmed = m.substr(begin, end - begin + 1);
  for (const auto& entry : model_whitelist()) {
    if (entry.base == *base) {
      for (const auto& allowed : entry.models) {
        if (allowed == trimmed) return &entry;
      }
    }
  }
  return nullptr;
}

bool is_whitelisted(std::string_view base_url, std::string_view model) {
  return find_whitelisted(base_url, model) != nullptr;
}

std::size_t listed_model_count() {
  std::size_t sum = 0;
  for (const auto& entry : model_whitelist()) sum += entry.models.size();
  return sum;
}

ConnectionView resolve_connection(std::string_view base_url, std::string_view model, bool has_key) {
  ConnectionView empty;
  empty.state = "unconfigured";
  std::string base{base_url};
  std::string m{model};
  auto trim = [](std::string& s) {
    const auto b = s.find_first_not_of(" \t\n\r");
    if (b == std::string::npos) {
      s.clear();
      return;
    }
    const auto e = s.find_last_not_of(" \t\n\r");
    s = s.substr(b, e - b + 1);
  };
  trim(base);
  trim(m);
  if (base.empty()) return empty;

  if (const auto* entry = find_whitelisted(base, m)) {
    ConnectionView view;
    view.state = has_key ? "ok" : "needs_key";
    view.entry_id = entry->id;
    view.family_id = entry->family;
    view.model_id = m;
    return view;
  }

  std::string host;
  if (auto parsed = parse_url(base)) {
    host = parsed->host;
    if (parsed->scheme == "https" && parsed->port.empty() && parsed->userinfo.empty()) {
      for (const auto& entry : model_whitelist()) {
        if (auto e = parse_url(entry.base); e && e->host == host) {
          ConnectionView view;
          view.state = "model_blocked";
          view.entry_id = entry.id;
          view.family_id = entry.family;
          view.legacy_host = host;
          view.legacy_model = m;
          return view;
        }
      }
    }
  }

  ConnectionView view;
  view.state = "legacy_blocked";
  view.legacy_host = host.empty() ? "（无法识别的地址）" : host;
  view.legacy_model = m;
  return view;
}

std::string public_chat_url(std::string_view raw) {
  auto parsed = parse_url(raw);
  if (!parsed) throw std::runtime_error("外接地址无效");
  if (parsed->scheme != "https") throw std::runtime_error("外接 API 只接受 https");
  if (!parsed->userinfo.empty()) throw std::runtime_error("地址里不要写账号");
  if (is_private_host(parsed->host)) throw std::runtime_error("不能连接内网地址");

  std::string path = parsed->path;
  while (!path.empty() && path.back() == '/') path.pop_back();
  constexpr std::string_view suffix = "/chat/completions";
  if (path.size() < suffix.size() || path.compare(path.size() - suffix.size(), suffix.size(), suffix) != 0) {
    if (path.empty()) path = "/chat/completions";
    else path += "/chat/completions";
  }
  std::ostringstream out;
  out << "https://" << parsed->host;
  if (!parsed->port.empty()) out << ':' << parsed->port;
  out << path;
  return out.str();
}

}  // namespace langao
