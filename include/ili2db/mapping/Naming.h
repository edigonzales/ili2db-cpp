#pragma once

// Naming policy and name registry
// (03-object-relational-mapping.md §17, 08-class-and-api-specification.md §C.25).
//
// The planner never concatenates SQL names ad hoc; NamingPolicy defines the
// preferred names and NameRegistry enforces uniqueness, truncation to the
// backend identifier limit and deterministic collision resolution.

#include "ili2db/mapping/BackendCapabilities.h"
#include "ili2db/mapping/MappingIds.h"
#include "ili2db/mapping/MappingOptions.h"
#include "ili2db/mapping/Table.h"

#include "ili2db/model/Types.h"

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace ili2db {
namespace mapping {

class NamingPolicy final {
public:
    NamingPolicy(NamingOptions options, BackendCapabilities capabilities);

    std::string preferredTableName(const model::ClassInfo& classInfo) const;
    std::string preferredSecondaryTableName(
        const model::ClassInfo& classInfo,
        const model::PropertyInfo& property,
        TableKind kind) const;
    std::string preferredColumnName(const PropertyPath& path) const;

    /// Qualification fallbacks for a table name in the configured
    /// qualification order: unqualified, topic-qualified, fully qualified.
    std::vector<std::string> tableNameCandidates(
        const model::ClassInfo& classInfo) const;

    std::size_t maxIdentifierLength() const noexcept { return maxLength_; }

private:
    std::string normalize(std::string name) const;

    NamingOptions options_;
    std::size_t maxLength_;
};

/// Registry with separate namespaces: tables, columns per table (indices and
/// constraints follow in later phases). Allocation is deterministic: same
/// allocation sequence yields identical names.
class NameRegistry final {
public:
    NameRegistry(NamingOptions options, BackendCapabilities capabilities);

    /// Allocates a table name from the preferred candidates. Later
    /// candidates serve as deterministic qualification fallbacks; if all
    /// collide, a deterministic numeric suffix is appended.
    std::string allocateTable(std::vector<std::string> candidates,
                              std::string stableSourceKey);
    std::string allocateTable(std::string preferred,
                              std::string stableSourceKey);

    std::string allocateColumn(TableId table,
                               std::string preferred,
                               std::string stableSourceKey);

    bool containsTable(std::string_view name) const;

private:
    std::string fit(std::string name) const;
    std::string fitWithSuffix(std::string base, int suffix) const;
    bool tableNameTaken(std::string_view name) const;
    bool columnNameTaken(const TableId& table, std::string_view name) const;

    NamingOptions options_;
    std::size_t maxLength_;
    std::set<std::string> tableNames_;
    std::map<std::string, std::set<std::string>> columnNames_;
};

} // namespace mapping
} // namespace ili2db
