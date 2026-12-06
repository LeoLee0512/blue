#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "langao/types.hpp"

namespace langao {

inline constexpr int kContextLimit = 1'000'000;
inline constexpr int kTranscriptLimit = 480'000;

struct SkillDef {
  std::string id;
  std::string name;
  std::string blurb;
  std::string prompt;
};

struct PluginDef {
  std::string id;
  std::string name;
  std::string blurb;
  std::string prompt;
};

struct OutlineSeed {
  std::string ref;
  std::string parent;
  NodeKind kind;
  std::string title;
  std::string summary;
};

const std::vector<std::string>& genres();
const std::vector<SkillDef>& skills();
const std::vector<PluginDef>& plugins();
const std::vector<std::string>& default_skill_ids();
const std::vector<std::string>& default_plugin_ids();
const std::vector<OutlineSeed>& empty_acts();
const VoiceDocs& empty_voice();

/** Stable system prompt — must stay aligned with engine.server.ts STABLE_SYSTEM. */
std::string stable_system_prompt();

std::vector<std::string> known_skill_ids(const std::vector<std::string>& ids);
std::vector<std::string> known_plugin_ids(const std::vector<std::string>& ids);

}  // namespace langao
