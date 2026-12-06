#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "langao/db.hpp"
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
