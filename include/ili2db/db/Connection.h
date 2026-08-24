#pragma once

// Minimal database execution abstraction (02-architecture.md §8,
// 08-class-and-api-specification.md §E.34–E.37).
//
// The db layer is an execution abstraction, not an SQL generator.
// Backend-specific options live in the concrete connection classes.

#include "ili2db/db/DbValue.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ili2db {
namespace db {

class Transaction {
public:
    virtual ~Transaction() = default;

    virtual void commit() = 0;
    virtual void rollback() = 0;

    /// True after commit() or rollback() was called; the destructor must
    /// roll back an unfinished transaction.
    virtual bool finished() const noexcept = 0;
};

class PreparedStatement {
public:
    virtual ~PreparedStatement() = default;

    virtual void execute(const std::vector<DbValue>& params) = 0;

    /// Default fallback: execute each batch immediately
    /// (08-class-and-api-specification.md §E.35).
    virtual void addBatch(const std::vector<DbValue>& params);
    virtual void flushBatch();
};

class RowCursor {
public:
    virtual ~RowCursor() = default;

    virtual bool next() = 0;
    virtual bool isNull(std::size_t column) const = 0;
    virtual DbValue value(std::size_t column) const = 0;
};

class Connection {
public:
    virtual ~Connection() = default;

    virtual std::unique_ptr<Transaction> beginTransaction() = 0;
    virtual void execute(std::string_view sql) = 0;
    virtual std::unique_ptr<PreparedStatement> prepare(
        std::string_view name, std::string_view sql) = 0;
    virtual std::unique_ptr<RowCursor> query(
        std::string_view sql, const std::vector<DbValue>& params) = 0;
};

} // namespace db
} // namespace ili2db
