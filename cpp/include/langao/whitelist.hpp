#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "langao/types.hpp"

namespace langao {

struct Filing {
  std::string name;
  std::string no;
  std::string batch;
};

struct ProviderFamily {
  std::string id;
  std::string display_name;
  bool aggregator{false};
  std::vector<Filing> filings;
  std::string filings_checked_at;
  std::string key_label_note;
  bool thinking_param{false};
};

struct WhitelistEntry {
  std::string id;
  std::string family;
  std::string label;
  std::string base;  // canonical, no trailing slash
  std::vector<std::string> models;
};

const std::vector<ProviderFamily>& provider_families();
const std::vector<WhitelistEntry>& model_whitelist();

/** Normalize to https://host/path without trailing slash or /chat/completions. */
std::optional<std::string> normalize_base(std::string_view raw);

const WhitelistEntry* find_whitelisted(std::string_view base_url, std::string_view model);
bool is_whitelisted(std::string_view base_url, std::string_view model);
std::size_t listed_model_count();

ConnectionView resolve_connection(std::string_view base_url, std::string_view model, bool has_key);

/** Build OpenAI-compatible chat completions URL; rejects private hosts / non-https. */
std::string public_chat_url(std::string_view raw);

inline constexpr std::string_view kNotListed =
    "这个接口地址和模型不在可用名单里，请在「连接」里改选名单内的服务商和模型。";

}  // namespace langao
