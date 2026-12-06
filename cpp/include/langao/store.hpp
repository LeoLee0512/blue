#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "langao/db.hpp"
#include "langao/graph.hpp"
#include "langao/secret_box.hpp"
#include "langao/types.hpp"

namespace langao {

struct NovelUpdate {
  std::string id;
  std::string title;
  std::string genre;
  std::string logline;
  std::string premise;
  std::string style_notes;
  std::string so_far;
  std::string ledger;
};

struct OutlineInput {
  std::string novel_id;
  std::optional<std::string> id;
  std::optional<std::string> parent_id;
  std::string kind;
  std::string title;
  std::string summary;
};

struct ChapterInput {
  std::string novel_id;
  std::optional<std::string> id;
  std::string title;
  std::string body;
  std::optional<std::string> node_id;
  std::optional<std::string> fact;
};

struct ChapterVersionView {
  std::string id;
  std::string parent_id;
  std::string title;
  std::string body;
  std::string fact;
  std::string created_at;
  bool head{false};
};

struct StagedChapter {
  std::string title;
  std::string body;
  std::string so_far;
  std::string fact;
};

struct StagedCharacter {
  std::string name;
  std::string role;
  std::string bio;
};

struct StagedWrites {
  std::optional<StagedChapter> chapter;
  std::optional<std::string> ledger;
  std::vector<StagedCharacter> characters;
};

struct ModelDoor {
  bool ok{false};
  std::string error;
  std::string url;
  std::string api_key;
  std::string model;
};

struct CharacterInput {
  std::string novel_id;
  std::optional<std::string> id;
  std::string name;
  std::string role;
  std::string bio;
};

class Store {
 public:
  Store(Database& db, SecretBoxConfig secrets);

  void ensure_account(std::string_view user_id);
  AccountSnapshot read_account(std::string_view user_id);
  std::optional<NovelDetail> read_detail(std::string_view user_id, std::string_view novel_id);

  Novel create_novel(std::string_view user_id, std::string_view title, std::string_view genre,
                     std::string_view logline);
  std::optional<Novel> update_novel(std::string_view user_id, const NovelUpdate& input);
  bool delete_novel(std::string_view user_id, std::string_view novel_id);

  std::optional<OutlineNode> save_outline_node(std::string_view user_id, const OutlineInput& input);
  bool delete_outline_node(std::string_view user_id, std::string_view novel_id, std::string_view node_id);
  std::optional<std::string> apply_template(std::string_view user_id, std::string_view novel_id, bool force);

  std::optional<Chapter> save_chapter(std::string_view user_id, const ChapterInput& input);
  bool delete_chapter(std::string_view user_id, std::string_view novel_id, std::string_view chapter_id);
  std::optional<std::vector<ChapterVersionView>> list_versions(std::string_view user_id, std::string_view novel_id,
                                                               std::string_view chapter_id);
  std::optional<Chapter> restore_chapter(std::string_view user_id, std::string_view novel_id,
                                         std::string_view chapter_id, std::string_view version_id);
  std::vector<ContinuityHit> check_continuity(std::string_view user_id, std::string_view novel_id,
                                              std::string_view proposed_title, std::string_view proposed_body);
  ModelDoor open_model(std::string_view user_id);
  /** Apply staged agent writes in one transaction. False rolls back. */
  bool commit_staged(std::string_view user_id, std::string_view novel_id, const StagedWrites& staged);

  std::optional<Character> save_character(std::string_view user_id, const CharacterInput& input);
  bool delete_character(std::string_view user_id, std::string_view novel_id, std::string_view character_id);

 private:
  void touch_novel(std::string_view user_id, std::string_view novel_id);
  std::optional<Novel> owned_novel(std::string_view user_id, std::string_view novel_id);
  Novel map_novel_row(const Database::Row& row) const;

  Database& db_;
  SecretBoxConfig secrets_;
};

}  // namespace langao
