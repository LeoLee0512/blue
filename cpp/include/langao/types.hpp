#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace langao {

enum class NodeKind { Volume, Chapter, Beat };

inline std::string to_string(NodeKind kind) {
  switch (kind) {
    case NodeKind::Volume:
      return "volume";
    case NodeKind::Chapter:
      return "chapter";
    case NodeKind::Beat:
      return "beat";
  }
  return "beat";
}

inline NodeKind node_kind_from(std::string_view value) {
  if (value == "volume") return NodeKind::Volume;
  if (value == "chapter") return NodeKind::Chapter;
  return NodeKind::Beat;
}

struct Novel {
  std::string id;
  std::string title;
  std::string genre;
  std::string logline;
  std::string premise;
  std::string style_notes;
  std::string so_far;
  std::string ledger;
  std::string commentary;
  std::string updated_at;
};

struct OutlineNode {
  std::string id;
  std::optional<std::string> parent_id;
  NodeKind kind{NodeKind::Chapter};
  std::string title;
  std::string summary;
  int sort_order{0};
  std::string status{"draft"};
};

struct Chapter {
  std::string id;
  std::optional<std::string> node_id;
  std::string title;
  std::string body;
  std::string fact;
  int sort_order{0};
  std::string updated_at;
};

struct Character {
  std::string id;
  std::string name;
  std::string role;
  std::string bio;
};

struct ChatMessage {
  std::string id;
  std::string role;  // user | assistant | tool
  std::string content;
  std::optional<std::string> tool_name;
  std::string created_at;
};

struct ConnectionView {
  std::string state;  // unconfigured | ok | needs_key | legacy_blocked | model_blocked
  std::string entry_id;
  std::string family_id;
  std::string model_id;
  std::optional<std::string> legacy_host;
  std::optional<std::string> legacy_model;
};

struct Settings {
  std::string provider{"custom"};
  std::string base_url;
  std::string model;
  bool has_key{false};
  bool usable{false};
  ConnectionView connection;
  std::string key_mask;
  std::vector<std::string> skills;
  std::vector<std::string> plugins;
  bool wild{false};
  bool web{false};
  std::string thinking{"mid"};  // low | mid | high
  int context_used{0};
};

struct UsageDay {
  std::string day;
  int tokens{0};
  int user_chars{0};
  int ai_chars{0};
};

struct NovelDetail {
  Novel novel;
  std::vector<OutlineNode> outline;
  std::vector<Chapter> chapters;
  std::vector<Character> characters;
  std::vector<ChatMessage> messages;
};

struct VoiceDocs {
  std::string portrait;
  std::string touch;
  std::string preference;
};

struct SourceNote {
  std::string id;
  std::string kind;  // work | favorite
  std::string title;
  std::string created_at;
};

struct Leaf {
  std::string id;
  std::string title;
  std::string body;
  std::string updated_at;
};

struct Seat {
  std::string id{"free"};
  std::int64_t until_unix{0};
  int novel_limit{1};  // negative means no cap
  bool learn{false};
  bool repeat_review{false};
};

struct AccountSnapshot {
  std::vector<Novel> novels;
  Settings settings;
  Seat seat;
  VoiceDocs voice;
  std::vector<SourceNote> sources;
  std::vector<UsageDay> usage;
};

}  // namespace langao
