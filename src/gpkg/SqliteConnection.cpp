#include "ili2db/gpkg/SqliteConnection.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"

#include <sqlite3.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace gpkg {

namespace {

using ili2db::Bytes;
using db::DbValue;
using db::DecimalValue;
using db::GeometryDbValue;
using db::Null;
using db::Uuid;

[[noreturn]] void databaseError(const std::string& message) {
    throw Ili2dbError(ErrorCode::DatabaseError, message);
}

void requireResult(int code, sqlite3* database,
                   const std::string& what) {
    if (code != SQLITE_OK) {
        std::string message = what;
        if (database != nullptr) {
            message += ": ";
            message += sqlite3_errmsg(database);
        }
        databaseError(message);
    }
}

/// sqlite3_bind_* helper for one DbValue.
void bindValue(sqlite3_stmt* statement, int index, const DbValue& value) {
    const int code = std::visit(
        [&](const auto& alternative) -> int {
            using T = std::decay_t<decltype(alternative)>;
            if constexpr (std::is_same_v<T, Null>) {
                return sqlite3_bind_null(statement, index);
            } else if constexpr (std::is_same_v<T, bool>) {
                return sqlite3_bind_int(statement, index,
                                        alternative ? 1 : 0);
            } else if constexpr (std::is_same_v<T, std::int32_t>) {
                return sqlite3_bind_int(statement, index,
                                        static_cast<int>(alternative));
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                return sqlite3_bind_int64(statement, index, alternative);
            } else if constexpr (std::is_same_v<T, double>) {
                return sqlite3_bind_double(statement, index, alternative);
            } else if constexpr (std::is_same_v<T, DecimalValue>) {
                return sqlite3_bind_text(statement, index,
                                         alternative.text.c_str(), -1,
                                         SQLITE_TRANSIENT);
            } else if constexpr (std::is_same_v<T, std::string>) {
                return sqlite3_bind_text(statement, index,
                                         alternative.c_str(), -1,
                                         SQLITE_TRANSIENT);
            } else if constexpr (std::is_same_v<T, Uuid>) {
                return sqlite3_bind_text(statement, index,
                                         alternative.text.c_str(), -1,
                                         SQLITE_TRANSIENT);
            } else if constexpr (std::is_same_v<T, Bytes>) {
                return sqlite3_bind_blob(
                    statement, index, alternative.data(),
                    static_cast<int>(alternative.size()), SQLITE_TRANSIENT);
            } else if constexpr (std::is_same_v<T, db::DateValue>) {
                return sqlite3_bind_text(statement, index,
                                         alternative.iso.c_str(), -1,
                                         SQLITE_TRANSIENT);
            } else if constexpr (std::is_same_v<T, db::TimeValue>) {
                return sqlite3_bind_text(statement, index,
                                         alternative.iso.c_str(), -1,
                                         SQLITE_TRANSIENT);
            } else if constexpr (std::is_same_v<T, db::TimestampValue>) {
                return sqlite3_bind_text(statement, index,
                                         alternative.iso.c_str(), -1,
                                         SQLITE_TRANSIENT);
            } else if constexpr (std::is_same_v<T, GeometryDbValue>) {
                // GeoPackage: the value is the encoded GeoPackageBinary
                // blob produced by the backend geometry binder.
                return sqlite3_bind_blob(
                    statement, index, alternative.bytes.data(),
                    static_cast<int>(alternative.bytes.size()),
                    SQLITE_TRANSIENT);
            }
            return SQLITE_ERROR;
        },
        value);
    requireResult(code, sqlite3_db_handle(statement), "sqlite3_bind");
}

/// sqlite3_column_* reader for one position.
DbValue readValue(sqlite3_stmt* statement, int column) {
    switch (sqlite3_column_type(statement, column)) {
    case SQLITE_NULL:
        return Null{};
    case SQLITE_INTEGER:
        return DbValue{
            static_cast<std::int64_t>(sqlite3_column_int64(statement,
                                                           column))};
    case SQLITE_FLOAT:
        return DbValue{sqlite3_column_double(statement, column)};
    case SQLITE_BLOB: {
        const auto* data = static_cast<const std::uint8_t*>(
            sqlite3_column_blob(statement, column));
        const int size = sqlite3_column_bytes(statement, column);
        return DbValue{Bytes(data, data + size)};
    }
    case SQLITE_TEXT:
    default:
        return DbValue{std::string(reinterpret_cast<const char*>(
            sqlite3_column_text(statement, column)))};
    }
}

class SqliteTransaction final : public db::Transaction {
public:
    explicit SqliteTransaction(sqlite3* database) : database_(database) {
        requireResult(sqlite3_exec(database_, "BEGIN", nullptr, nullptr,
                                   nullptr),
                      database_, "BEGIN");
    }

    ~SqliteTransaction() override {
        if (!finished_) {
            sqlite3_exec(database_, "ROLLBACK", nullptr, nullptr, nullptr);
        }
    }

    void commit() override {
        if (finished_) {
            databaseError("transaction already finished");
        }
        finished_ = true;
        requireResult(sqlite3_exec(database_, "COMMIT", nullptr, nullptr,
                                   nullptr),
                      database_, "COMMIT");
    }

    void rollback() override {
        if (finished_) {
            return;
        }
        finished_ = true;
        requireResult(sqlite3_exec(database_, "ROLLBACK", nullptr, nullptr,
                                   nullptr),
                      database_, "ROLLBACK");
    }

    bool finished() const noexcept override { return finished_; }

private:
    sqlite3* database_;
    bool finished_ = false;
};

class SqlitePreparedStatement final : public db::PreparedStatement {
public:
    SqlitePreparedStatement(sqlite3* database, std::string sql)
        : database_(database), sql_(std::move(sql)) {
        requireResult(sqlite3_prepare_v2(database_, sql_.c_str(), -1,
                                         &statement_, nullptr),
                      database_, "sqlite3_prepare_v2 " + sql_);
    }

    ~SqlitePreparedStatement() override {
        if (statement_ != nullptr) {
            sqlite3_finalize(statement_);
        }
    }

    void execute(const std::vector<DbValue>& params) override {
        requireResult(sqlite3_reset(statement_), database_, "sqlite3_reset");
        requireResult(sqlite3_clear_bindings(statement_), database_,
                      "sqlite3_clear_bindings");
        for (std::size_t index = 0; index < params.size(); ++index) {
            bindValue(statement_, static_cast<int>(index + 1), params[index]);
        }
        const int code = sqlite3_step(statement_);
        if (code != SQLITE_DONE && code != SQLITE_ROW) {
            databaseError(std::string("sqlite3_step ") + sql_ + ": " +
                          sqlite3_errmsg(database_));
        }
    }

private:
    sqlite3* database_;
    std::string sql_;
    sqlite3_stmt* statement_ = nullptr;
};

class SqliteRowCursor final : public db::RowCursor {
public:
    explicit SqliteRowCursor(sqlite3_stmt* statement)
        : statement_(statement) {}

    ~SqliteRowCursor() override {
        if (statement_ != nullptr) {
            sqlite3_finalize(statement_);
        }
    }

    bool next() override {
        const int code = sqlite3_step(statement_);
        if (code == SQLITE_ROW) {
            return true;
        }
        if (code == SQLITE_DONE) {
            return false;
        }
        databaseError(std::string("sqlite3_step: ") +
                      sqlite3_errmsg(sqlite3_db_handle(statement_)));
    }

    bool isNull(std::size_t column) const override {
        return sqlite3_column_type(statement_, static_cast<int>(column)) ==
               SQLITE_NULL;
    }

    DbValue value(std::size_t column) const override {
        return readValue(statement_, static_cast<int>(column));
    }

private:
    sqlite3_stmt* statement_;
};

} // namespace

struct SqliteConnection::Impl final {
    explicit Impl(sqlite3* database) : database(database) {}

    ~Impl() {
        if (database != nullptr) {
            sqlite3_close(database);
        }
    }

    sqlite3* database = nullptr;
};

SqliteConnection SqliteConnection::open(const SqliteOptions& options) {
    sqlite3* database = nullptr;
    const int flags = options.readOnly ? SQLITE_OPEN_READONLY
                                       : SQLITE_OPEN_READWRITE |
                                             SQLITE_OPEN_CREATE;
    const int code = sqlite3_open_v2(options.path.c_str(), &database, flags,
                                     nullptr);
    if (code != SQLITE_OK) {
        std::string message = "cannot open sqlite database '" +
                              options.path + "'";
        if (database != nullptr) {
            message += ": ";
            message += sqlite3_errmsg(database);
            sqlite3_close(database);
        }
        databaseError(message);
    }
    sqlite3_busy_timeout(database, 5000);
    return SqliteConnection(std::make_unique<Impl>(database));
}

SqliteConnection::SqliteConnection(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

SqliteConnection::SqliteConnection(SqliteConnection&& other) noexcept =
    default;
SqliteConnection& SqliteConnection::operator=(
    SqliteConnection&& other) noexcept = default;

SqliteConnection::~SqliteConnection() = default;

std::unique_ptr<db::Transaction> SqliteConnection::beginTransaction() {
    return std::make_unique<SqliteTransaction>(impl_->database);
}

void SqliteConnection::execute(std::string_view sql) {
    requireResult(sqlite3_exec(impl_->database, std::string(sql).c_str(),
                               nullptr, nullptr, nullptr),
                  impl_->database, "sqlite3_exec");
}

std::unique_ptr<db::PreparedStatement> SqliteConnection::prepare(
    std::string_view name, std::string_view sql) {
    (void)name;
    return std::make_unique<SqlitePreparedStatement>(impl_->database,
                                                     std::string(sql));
}

std::unique_ptr<db::RowCursor> SqliteConnection::query(
    std::string_view sql, const std::vector<db::DbValue>& params) {
    sqlite3_stmt* statement = nullptr;
    requireResult(sqlite3_prepare_v2(impl_->database,
                                     std::string(sql).c_str(), -1,
                                     &statement, nullptr),
                  impl_->database, "sqlite3_prepare_v2");
    for (std::size_t index = 0; index < params.size(); ++index) {
        bindValue(statement, static_cast<int>(index + 1), params[index]);
    }
    return std::make_unique<SqliteRowCursor>(statement);
}

} // namespace gpkg
} // namespace ili2db
