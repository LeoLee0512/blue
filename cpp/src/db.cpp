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
  mutable std::mutex mu;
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
    std::lock_guard<std::mutex> lock(impl_->mu);
    PQfinish(impl_->conn);
    impl_->conn = nullptr;
  }
}

bool Database::connected() const { return impl_ && impl_->conn != nullptr; }

std::string Database::last_error() const {
  if (!impl_) return "no impl";
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->error;
}

bool Database::last_ok() const {
  if (!impl_) return false;
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->ok;
}

bool Database::exec(std::string_view sql) {
  if (!connected()) return false;
  std::lock_guard<std::mutex> lock(impl_->mu);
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
      std::lock_guard<std::mutex> lock(impl_->mu);
      impl_->error = "cannot open " + std::string(path);
    }
    return false;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return exec(ss.str());
}

std::vector<Database::Row> Database::query(std::string_view sql, const std::vector<std::string>& params) {
  std::vector<Row> rows;
  if (!connected()) return rows;

  std::lock_guard<std::mutex> lock(impl_->mu);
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

}  // namespace langao
