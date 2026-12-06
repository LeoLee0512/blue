#include "langao/db.hpp"

#include <fstream>
#include <mutex>
#include <sstream>

#include <libpq-fe.h>

namespace langao {

struct Database::Impl {
  PGconn* conn{nullptr};
  std::string error;
  bool ok{false};
  int tx_depth{0};
  // Recursive so last_ok/query can run on the thread that already holds the lock inside run_tx.
  // Nested run_tx is rejected via tx_depth, so a second BEGIN cannot commit the outer transaction.
  mutable std::recursive_mutex mu;
};

Database::Database(std::string connection_uri) : impl_(std::make_unique<Impl>()) {
  if (connection_uri.empty()) {
    impl_->error = "DATABASE_URL empty";
    return;
  }
  impl_->conn = PQconnectdb(connection_uri.c_str());
  if (PQstatus(impl_->conn) != CONNECTION_OK) {
    impl_->error = PQerrorMessage(impl_->conn);
    PQfinish(impl_->conn);
    impl_->conn = nullptr;
  }
}

Database::~Database() {
  if (impl_ && impl_->conn) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mu);
    PQfinish(impl_->conn);
    impl_->conn = nullptr;
  }
}

bool Database::connected() const { return impl_ && impl_->conn != nullptr; }

std::string Database::last_error() const {
  if (!impl_) return "no impl";
  std::lock_guard<std::recursive_mutex> lock(impl_->mu);
  return impl_->error;
}

bool Database::last_ok() const {
  if (!impl_) return false;
  std::lock_guard<std::recursive_mutex> lock(impl_->mu);
  return impl_->ok;
}

bool Database::exec(std::string_view sql) {
  if (!connected()) return false;
  std::lock_guard<std::recursive_mutex> lock(impl_->mu);
  PGresult* res = PQexec(impl_->conn, std::string(sql).c_str());
  const ExecStatusType status = PQresultStatus(res);
  const bool ok = status == PGRES_COMMAND_OK || status == PGRES_TUPLES_OK;
  impl_->ok = ok;
  if (!ok) impl_->error = PQerrorMessage(impl_->conn);
  PQclear(res);
  return ok;
}

bool Database::exec_file(std::string_view path) {
  std::ifstream in{std::string(path)};
  if (!in) {
    if (impl_) {
      std::lock_guard<std::recursive_mutex> lock(impl_->mu);
      impl_->error = "cannot open " + std::string(path);
    }
    return false;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return exec(ss.str());
}

std::vector<Database::Row> Database::query_unlocked(std::string_view sql, const std::vector<std::string>& params) {
  std::vector<Row> rows;
  if (!impl_->conn) return rows;
  std::vector<const char*> values;
  values.reserve(params.size());
  for (const auto& p : params) values.push_back(p.c_str());

  PGresult* res = PQexecParams(impl_->conn, std::string(sql).c_str(), static_cast<int>(params.size()),
                               nullptr, values.data(), nullptr, nullptr, 0);
  const auto status = PQresultStatus(res);
  // DML without RETURNING is COMMAND_OK and still a successful write.
  if (status != PGRES_TUPLES_OK && status != PGRES_COMMAND_OK) {
    impl_->ok = false;
    impl_->error = PQerrorMessage(impl_->conn);
    PQclear(res);
    return rows;
  }
  impl_->ok = true;
  if (status == PGRES_COMMAND_OK) {
    PQclear(res);
    return rows;
  }

  const int nrows = PQntuples(res);
  const int ncols = PQnfields(res);
  rows.reserve(static_cast<std::size_t>(nrows));
  for (int r = 0; r < nrows; ++r) {
    Row row;
    row.cols.reserve(static_cast<std::size_t>(ncols));
    for (int c = 0; c < ncols; ++c) {
      if (PQgetisnull(res, r, c)) row.cols.emplace_back();
      else row.cols.emplace_back(PQgetvalue(res, r, c));
    }
    rows.push_back(std::move(row));
  }
  PQclear(res);
  return rows;
}

std::vector<Database::Row> Database::query(std::string_view sql, const std::vector<std::string>& params) {
  if (!connected()) return {};
  std::lock_guard<std::recursive_mutex> lock(impl_->mu);
  return query_unlocked(sql, params);
}

std::vector<Database::Row> Database::tx_query(std::string_view sql, const std::vector<std::string>& params) {
  if (!impl_ || impl_->tx_depth == 0) return {};
  return query_unlocked(sql, params);
}

bool Database::run_tx(const std::function<bool(Database&)>& fn) {
  if (!connected()) return false;
  std::lock_guard<std::recursive_mutex> lock(impl_->mu);
  if (impl_->tx_depth > 0) {
    impl_->ok = false;
    impl_->error = "事务不能嵌套";
    return false;
  }
  PGresult* begin = PQexec(impl_->conn, "BEGIN");
  const bool began = PQresultStatus(begin) == PGRES_COMMAND_OK;
  PQclear(begin);
  if (!began) {
    impl_->ok = false;
    impl_->error = PQerrorMessage(impl_->conn);
    return false;
  }
  impl_->tx_depth += 1;
  bool ok = false;
  try {
    ok = fn(*this) && impl_->ok;
  } catch (...) {
    impl_->tx_depth -= 1;
    PGresult* rollback = PQexec(impl_->conn, "ROLLBACK");
    PQclear(rollback);
    throw;
  }
  impl_->tx_depth -= 1;
  PGresult* end = PQexec(impl_->conn, ok ? "COMMIT" : "ROLLBACK");
  const bool ended = PQresultStatus(end) == PGRES_COMMAND_OK;
  if (!ended) impl_->error = PQerrorMessage(impl_->conn);
  PQclear(end);
  impl_->ok = ok && ended;
  return impl_->ok;
}

}  // namespace langao
