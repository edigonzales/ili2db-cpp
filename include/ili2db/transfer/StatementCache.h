#pragma once

// StatementCache — one prepared statement per table/mutation kind, built
// once from the MappingCatalog (04 §16, 08 §G.47).
//
// MUST: parameter order follows TableMapping.columns (never a hashmap
// order); SQL text is produced by the backend dialect; no user value is
// ever concatenated into SQL (AGENTS.md §14).

#include "ili2db/db/Connection.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/schema/SqlDialect.h"

#include <map>
#include <memory>
#include <string>

namespace ili2db {
namespace transfer {

class StatementCache final {
public:
    StatementCache(db::Connection& connection,
                   const schema::SqlDialect& dialect,
                   const mapping::MappingCatalog& catalog);

    /// INSERT statement covering every column of the table (in column
    /// order); bind parameters in the same order as RowMutation.values.
    db::PreparedStatement& insert(mapping::TableId table);

    /// UPDATE for deferred internal references, keyed by the patched
    /// (table, column) pair (04 §13.2).
    db::PreparedStatement& deferredReferenceUpdate(
        mapping::TableId table, mapping::ColumnId column);

    /// Flushes all cached statements (currently no-op: statements execute
    /// immediately).
    void flush();

private:
    db::Connection& connection_;
    const schema::SqlDialect& dialect_;
    const mapping::MappingCatalog& catalog_;
    std::map<std::string, std::unique_ptr<db::PreparedStatement>> inserts_;
    std::map<std::string, std::unique_ptr<db::PreparedStatement>> updates_;
    std::size_t statementCounter_ = 0;

    std::string nextStatementName(const char* prefix);
};

} // namespace transfer
} // namespace ili2db
