#pragma once

// PgConnection — libpq-backed db::Connection
// (08-class-and-api-specification.md §H.56).
//
// libpq types never leak into public headers (08-class-and-api-specification
// §K.71): the implementation uses PImpl and maps driver errors to
// ili2db::DatabaseError with the original server text as detail
// (AGENTS.md §13).

#include "ili2db/db/Connection.h"
#include "ili2db/postgres/PgConnectionOptions.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ili2db {
namespace postgres {

class PgConnection final : public db::Connection {
public:
    static PgConnection connect(const PgConnectionOptions& options);

    PgConnection(PgConnection&& other) noexcept;
    PgConnection& operator=(PgConnection&& other) noexcept;
    ~PgConnection() override;

    PgConnection(const PgConnection&) = delete;
    PgConnection& operator=(const PgConnection&) = delete;

    std::unique_ptr<db::Transaction> beginTransaction() override;
    void execute(std::string_view sql) override;
    std::unique_ptr<db::PreparedStatement> prepare(
        std::string_view name, std::string_view sql) override;
    std::unique_ptr<db::RowCursor> query(
        std::string_view sql, const std::vector<db::DbValue>& params) override;

    /// True when the connection is healthy (PQstatus == CONNECTION_OK).
    bool healthy() const;

private:
    struct Impl;
    explicit PgConnection(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

} // namespace postgres
} // namespace ili2db
