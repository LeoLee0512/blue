#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace langao {

class Database {
 public:
  explicit Database(std::string connection_uri);
  ~Database();

  Database(const Database&) = delete;
  Database& operator=(const Database&) = delete;

  bool connected() const;
  std::string last_error() const;
  /** False when the most recent exec/query failed (empty rows alone are not a failure). */
  bool last_ok() const;

  /** Run a SQL file (multiple statements). Returns false on failure. */
  bool exec_file(std::string_view path);

  /** Simple exec without result rows. Serialized on the shared PGconn. */
  bool exec(std::string_view sql);

  struct Row {
    std::vector<std::string> cols;
  };

  /** Parameterized query with $1..$n placeholders. Serialized on the shared PGconn. */
  std::vector<Row> query(std::string_view sql, const std::vector<std::string>& params = {});

  /**
   * Hold the connection lock across BEGIN/COMMIT.
   * `fn` must use `tx_query` on this same Database, not `query` (that would deadlock).
   */
  bool run_tx(const std::function<bool(Database&)>& fn);
  std::vector<Row> tx_query(std::string_view sql, const std::vector<std::string>& params = {});

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  std::vector<Row> query_unlocked(std::string_view sql, const std::vector<std::string>& params);
};

}  // namespace langao
