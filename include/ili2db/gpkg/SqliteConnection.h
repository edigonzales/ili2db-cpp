#pragma once

// SqliteConnection — sqlite3-backed db::Connection
// (08-class-and-api-specification.md §I.60). sqlite3 types never leak into
// public headers (PImpl); driver errors carry the original message.

#include "ili2db/db/Connection.h"
#include "ili2db/gpkg/SqliteOptions.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ili2db {
namespace gpkg {

class SqliteConnection final : public db::Connection {
public:
    static SqliteConnection open(const SqliteOptions& options);

    SqliteConnection(SqliteConnection&& other) noexcept;
    SqliteConnection& operator=(SqliteConnection&& other) noexcept;
    ~SqliteConnection() override;

    SqliteConnection(const SqliteConnection&) = delete;
    SqliteConnection& operator=(const SqliteConnection&) = delete;

    std::unique_ptr<db::Transaction> beginTransaction() override;
    void execute(std::string_view sql) override;
    std::unique_ptr<db::PreparedStatement> prepare(
        std::string_view name, std::string_view sql) override;
    std::unique_ptr<db::RowCursor> query(
        std::string_view sql, const std::vector<db::DbValue>& params) override;

private:
    struct Impl;
    explicit SqliteConnection(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
};

} // namespace gpkg
} // namespace ili2db
