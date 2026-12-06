#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "langao/db.hpp"
#include "langao/secret_box.hpp"
#include "langao/types.hpp"

namespace langao {

class Store {
 public:
  Store(Database& db, SecretBoxConfig secrets);

  void ensure_account(std::string_view user_id);
  AccountSnapshot read_account(std::string_view user_id);
  std::optional<NovelDetail> read_detail(std::string_view user_id, std::string_view novel_id);

  Novel create_novel(std::string_view user_id, std::string_view title, std::string_view genre,
                     std::string_view logline);

  bool delete_novel(std::string_view user_id, std::string_view novel_id);

 private:
  Database& db_;
  SecretBoxConfig secrets_;
};

}  // namespace langao
