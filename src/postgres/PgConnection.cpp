#include "ili2db/postgres/PgConnection.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"

#include <libpq-fe.h>

#include <cstdio>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace postgres {

namespace {

using db::DbValue;
using db::DecimalValue;
using db::GeometryDbValue;
using db::Null;
using db::Uuid;
using ::ili2db::Bytes;

constexpr Oid kBoolOid = 16;
constexpr Oid kByteaOid = 17;
constexpr Oid kInt8Oid = 20;
constexpr Oid kInt2Oid = 21;
constexpr Oid kInt4Oid = 23;
constexpr Oid kTextOid = 25;
constexpr Oid kFloat4Oid = 700;
constexpr Oid kFloat8Oid = 701;
constexpr Oid kNumericOid = 1700;
constexpr Oid kVarcharOid = 1043;
constexpr Oid kBpcharOid = 1042;
constexpr Oid kDateOid = 1082;
constexpr Oid kTimeOid = 1083;
constexpr Oid kTimestampOid = 1114;
constexpr Oid kTimestamptzOid = 1184;
constexpr Oid kUuidOid = 2950;

/// libpq driver errors keep the original server text in the message
/// (AGENTS.md §13); no secrets are ever included.
[[noreturn]] void databaseError(const std::string& message) {
    throw Ili2dbError(ErrorCode::DatabaseError, message);
}

void requireResult(PGconn* connection, PGresult* result,
                   const std::string& what) {
    if (result == nullptr) {
        databaseError(what + ": " + PQerrorMessage(connection));
    }
    const ExecStatusType status = PQresultStatus(result);
    if (status != PGRES_COMMAND_OK && status != PGRES_TUPLES_OK) {
        const char* primary =
            PQresultErrorField(result, PG_DIAG_MESSAGE_PRIMARY);
        const char* detail = PQresultErrorField(result, PG_DIAG_MESSAGE_DETAIL);
        std::string message = what;
        if (primary != nullptr) {
            message += ": ";
            message += primary;
        }
        if (detail != nullptr) {
            message += " (";
            message += detail;
            message += ")";
        }
        const char* sqlState = PQresultErrorField(result, PG_DIAG_SQLSTATE);
        if (sqlState != nullptr) {
            message += " [SQLSTATE ";
            message += sqlState;
            message += "]";
        }
        PQclear(result);
        databaseError(message);
    }
}

std::string valueText(const PGresult* result, int row, int column) {
    const char* value = PQgetvalue(result, row, column);
    return value == nullptr ? std::string() : std::string(value);
}

Bytes decodeHexBytes(std::string_view hex) {
    Bytes bytes;
    if (hex.size() >= 2 && hex[0] == '\\' && hex[1] == 'x') {
        hex.remove_prefix(2);
    }
    bytes.reserve(hex.size() / 2);
    const auto nibble = [](char character) -> int {
        if (character >= '0' && character <= '9') {
            return character - '0';
        }
        if (character >= 'a' && character <= 'f') {
            return character - 'a' + 10;
        }
        if (character >= 'A' && character <= 'F') {
            return character - 'A' + 10;
        }
        return -1;
    };
    for (std::size_t index = 0; index + 1 < hex.size(); index += 2) {
        const int high = nibble(hex[index]);
        const int low = nibble(hex[index + 1]);
        if (high < 0 || low < 0) {
            databaseError("unexpected bytea hex value: " + std::string(hex));
        }
        bytes.push_back(static_cast<std::uint8_t>((high << 4) | low));
    }
    return bytes;
}

/// Text representation used for text-format libpq parameters.
std::string bindTextValue(const DbValue& param) {
    return std::visit(
        [](const auto& alternative) -> std::string {
            using T = std::decay_t<decltype(alternative)>;
            if constexpr (std::is_same_v<T, Null>) {
                return {};
            } else if constexpr (std::is_same_v<T, bool>) {
                return alternative ? "t" : "f";
            } else if constexpr (std::is_same_v<T, std::int32_t>) {
                return std::to_string(alternative);
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                return std::to_string(alternative);
            } else if constexpr (std::is_same_v<T, double>) {
                char buffer[64];
                std::snprintf(buffer, sizeof(buffer), "%.17g", alternative);
                return buffer;
            } else if constexpr (std::is_same_v<T, DecimalValue>) {
                return alternative.text;
            } else if constexpr (std::is_same_v<T, std::string>) {
                return alternative;
            } else if constexpr (std::is_same_v<T, Uuid>) {
                return alternative.text;
            } else if constexpr (std::is_same_v<T, Bytes>) {
                std::string hex = "\\x";
                for (const std::uint8_t byte : alternative) {
                    constexpr char digits[] = "0123456789abcdef";
                    hex += digits[byte >> 4];
                    hex += digits[byte & 0x0f];
                }
                return hex;
            } else if constexpr (std::is_same_v<T, db::DateValue>) {
                return alternative.iso;
            } else if constexpr (std::is_same_v<T, db::TimeValue>) {
                return alternative.iso;
            } else if constexpr (std::is_same_v<T, db::TimestampValue>) {
                return alternative.iso;
            } else if constexpr (std::is_same_v<T, GeometryDbValue>) {
                // Geometry binds in binary format; text binding is not
                // supported (postgis geometry input would need an explicit
                // function call in the SQL expression).
                databaseError("geometry values cannot be bound in text "
                              "format");
            }
            return {};
        },
        param);
}

void bindParameters(const std::vector<DbValue>& params,
                    std::vector<const char*>& values,
                    std::vector<int>& lengths,
                    std::vector<int>& formats,
                    std::vector<std::string>& storage) {
    for (const DbValue& param : params) {
        if (std::holds_alternative<Null>(param)) {
            values.push_back(nullptr);
            lengths.push_back(0);
            formats.push_back(0);
            continue;
        }
        const auto* geometry = std::get_if<GeometryDbValue>(&param);
        if (geometry != nullptr) {
            values.push_back(
                reinterpret_cast<const char*>(geometry->bytes.data()));
            lengths.push_back(static_cast<int>(geometry->bytes.size()));
            formats.push_back(1);  // binary: EWKB/WKB passthrough
            continue;
        }
        storage.push_back(bindTextValue(param));
        values.push_back(storage.back().c_str());
        lengths.push_back(0);
        formats.push_back(0);
    }
}

class PgTransaction final : public db::Transaction {
public:
    explicit PgTransaction(PGconn* connection) : connection_(connection) {
        PGresult* result = PQexec(connection_, "BEGIN");
        requireResult(connection_, result, "BEGIN");
        PQclear(result);
    }

    ~PgTransaction() override {
        if (!finished_) {
            PGresult* result = PQexec(connection_, "ROLLBACK");
            if (result != nullptr) {
                PQclear(result);
            }
        }
    }

    void commit() override {
        if (finished_) {
            databaseError("transaction already finished");
        }
        finished_ = true;
        PGresult* result = PQexec(connection_, "COMMIT");
        requireResult(connection_, result, "COMMIT");
        PQclear(result);
    }

    void rollback() override {
        if (finished_) {
            return;
        }
        finished_ = true;
        PGresult* result = PQexec(connection_, "ROLLBACK");
        requireResult(connection_, result, "ROLLBACK");
        PQclear(result);
    }

    bool finished() const noexcept override { return finished_; }

private:
    PGconn* connection_;
    bool finished_ = false;
};

class PgPreparedStatement final : public db::PreparedStatement {
public:
    PgPreparedStatement(PGconn* connection, std::string name,
                        std::string sql)
        : connection_(connection),
          name_(std::move(name)),
          sql_(std::move(sql)) {
        PGresult* result =
            PQprepare(connection_, name_.c_str(), sql_.c_str(), 0, nullptr);
        requireResult(connection_, result, "PQprepare " + sql_);
        PQclear(result);
    }

    ~PgPreparedStatement() override {
        if (connection_ != nullptr && !name_.empty() &&
            PQstatus(connection_) == CONNECTION_OK) {
            PGresult* result =
                PQexec(connection_, ("DEALLOCATE " + name_).c_str());
            if (result != nullptr) {
                PQclear(result);
            }
        }
    }

    void execute(const std::vector<DbValue>& params) override {
        std::vector<const char*> values;
        std::vector<int> lengths;
        std::vector<int> formats;
        std::vector<std::string> storage;
        values.reserve(params.size());
        lengths.reserve(params.size());
        formats.reserve(params.size());
        storage.reserve(params.size());
        bindParameters(params, values, lengths, formats, storage);

        PGresult* result = PQexecPrepared(
            connection_, name_.c_str(), static_cast<int>(params.size()),
            values.data(), lengths.data(), formats.data(), 0);
        requireResult(connection_, result, "PQexecPrepared " + sql_);
        PQclear(result);
    }

private:
    PGconn* connection_;
    std::string name_;
    std::string sql_;
};

class PgRowCursor final : public db::RowCursor {
public:
    explicit PgRowCursor(PGresult* result) : result_(result) {}

    ~PgRowCursor() override {
        if (result_ != nullptr) {
            PQclear(result_);
        }
    }

    bool next() override {
        if (row_ + 1 < PQntuples(result_)) {
            ++row_;
            return true;
        }
        return false;
    }

    bool isNull(std::size_t column) const override {
        return PQgetisnull(result_, row_, static_cast<int>(column)) == 1;
    }

    DbValue value(std::size_t column) const override {
        const int index = static_cast<int>(column);
        if (PQgetisnull(result_, row_, index) == 1) {
            return Null{};
        }
        const Oid type = PQftype(result_, index);
        const std::string text = valueText(result_, row_, index);
        switch (type) {
        case kBoolOid:
            return DbValue{text == "t"};
        case kInt2Oid:
        case kInt4Oid:
            return DbValue{static_cast<std::int32_t>(std::stol(text))};
        case kInt8Oid:
            return DbValue{static_cast<std::int64_t>(std::stoll(text))};
        case kFloat4Oid:
        case kFloat8Oid:
            return DbValue{std::stod(text)};
        case kNumericOid:
            return DbValue{DecimalValue{text}};
        case kByteaOid:
            return DbValue{decodeHexBytes(text)};
        case kUuidOid:
            return DbValue{Uuid{text}};
        case kDateOid:
            return DbValue{db::DateValue{text}};
        case kTimeOid:
            return DbValue{db::TimeValue{text}};
        case kTimestampOid:
        case kTimestamptzOid:
            return DbValue{db::TimestampValue{text}};
        case kTextOid:
        case kVarcharOid:
        case kBpcharOid:
        default:
            // Everything else (xml, json, geometry text form, ...) is
            // returned as its text representation; geometry value decoding
            // via ST_AsEWKB is the transfer layer's contract (phase 6).
            return DbValue{text};
        }
    }

private:
    PGresult* result_;
    int row_ = -1;
};

} // namespace

struct PgConnection::Impl final {
    explicit Impl(PGconn* connection) : connection(connection) {}

    ~Impl() {
        if (connection != nullptr) {
            PQfinish(connection);
        }
    }

    PGconn* connection = nullptr;
};

PgConnection PgConnection::connect(const PgConnectionOptions& options) {
    std::vector<std::pair<const char*, std::string>> parameters;
    const auto add = [&](const char* key, std::string value) {
        if (!value.empty()) {
            parameters.emplace_back(key, std::move(value));
        }
    };
    add("host", options.host);
    add("port", std::to_string(options.port));
    add("dbname", options.database);
    add("user", options.user);
    add("password", options.password);
    if (options.sslMode.has_value()) {
        add("sslmode", *options.sslMode);
    }
    add("connect_timeout", std::to_string(options.connectTimeoutSeconds));

    // Pointer arrays are built only after the value strings are complete:
    // short strings use the small-string optimization and must not move
    // while libpq reads them.
    std::vector<const char*> keys;
    std::vector<const char*> values;
    keys.reserve(parameters.size() + 1);
    values.reserve(parameters.size() + 1);
    for (const auto& parameter : parameters) {
        keys.push_back(parameter.first);
        values.push_back(parameter.second.c_str());
    }
    keys.push_back(nullptr);
    values.push_back(nullptr);

    PGconn* connection =
        PQconnectdbParams(keys.data(), values.data(), /*expand_dbname=*/0);
    if (connection == nullptr) {
        databaseError("out of memory while connecting to PostgreSQL");
    }
    if (PQstatus(connection) != CONNECTION_OK) {
        const char* message = PQerrorMessage(connection);
        std::string full = "cannot connect to PostgreSQL";
        if (message != nullptr && message[0] != '\0') {
            full += ": ";
            full += message;
        }
        PQfinish(connection);
        databaseError(full);
    }
    return PgConnection(std::make_unique<Impl>(connection));
}

PgConnection::PgConnection(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

PgConnection::PgConnection(PgConnection&& other) noexcept = default;
PgConnection& PgConnection::operator=(PgConnection&& other) noexcept =
    default;

PgConnection::~PgConnection() = default;

std::unique_ptr<db::Transaction> PgConnection::beginTransaction() {
    return std::make_unique<PgTransaction>(impl_->connection);
}

void PgConnection::execute(std::string_view sql) {
    PGresult* result = PQexec(impl_->connection, std::string(sql).c_str());
    requireResult(impl_->connection, result, "execute");
    PQclear(result);
}

std::unique_ptr<db::PreparedStatement> PgConnection::prepare(
    std::string_view name, std::string_view sql) {
    return std::make_unique<PgPreparedStatement>(impl_->connection,
                                                 std::string(name),
                                                 std::string(sql));
}

std::unique_ptr<db::RowCursor> PgConnection::query(
    std::string_view sql, const std::vector<db::DbValue>& params) {
    std::vector<const char*> values;
    std::vector<int> lengths;
    std::vector<int> formats;
    std::vector<std::string> storage;
    values.reserve(params.size());
    lengths.reserve(params.size());
    formats.reserve(params.size());
    storage.reserve(params.size());
    bindParameters(params, values, lengths, formats, storage);

    PGresult* result = PQexecParams(impl_->connection,
                                    std::string(sql).c_str(),
                                    static_cast<int>(params.size()),
                                    nullptr, values.data(), lengths.data(),
                                    formats.data(), 0);
    requireResult(impl_->connection, result, "query");
    return std::make_unique<PgRowCursor>(result);
}

bool PgConnection::healthy() const {
    return impl_->connection != nullptr &&
           PQstatus(impl_->connection) == CONNECTION_OK;
}

} // namespace postgres
} // namespace ili2db
