#pragma once

// SqlDialect — renders schema IR to executable SQL statements
// (05-database-backends.md §4, 08-class-and-api-specification.md §D.32).

#include "ili2db/mapping/PropertyMapping.h"
#include "ili2db/mapping/Table.h"
#include "ili2db/schema/Schema.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace ili2db {
namespace schema {

struct SqlStatement final {
    std::string sql;
};

class SqlDialect {
public:
    virtual ~SqlDialect() = default;

    /// Render the full create DDL for a schema. Statement order matters and
    /// is deterministic (02-architecture.md §14).
    virtual std::vector<SqlStatement> renderCreate(
        const Schema& schema) const = 0;

    /// Runtime SQL builders used by the transfer layer (phase 6). Backends
    /// must fail closed with UnsupportedFeature while unimplemented.
    virtual std::string renderInsert(
        const mapping::TableMapping& table) const = 0;
    virtual std::string renderDeferredReferenceUpdate(
        const mapping::ReferenceMapping& reference) const = 0;

    virtual std::string quoteIdentifier(std::string_view identifier) const = 0;

    /// Parameter placeholder for the given 1-based parameter index, e.g.
    /// "$1" (PostgreSQL) or "?" (SQLite).
    virtual std::string placeholder(std::size_t index) const = 0;
};

} // namespace schema
} // namespace ili2db
