#pragma once

// Schema IR (05-database-backends.md §2, 08-class-and-api-specification.md
// §D.30). Plain value objects only: the schema module knows nothing about
// INTERLIS (02-architecture.md §7) and nothing about database connections.

#include "ili2db/mapping/MappingIds.h"
#include "ili2db/schema/DataType.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ili2db {
namespace schema {

/// Backend type policy for SchemaLowerer. The lowerer itself has no
/// connection and no dialect (08-class-and-api-specification.md §D.31).
enum class Backend {
    Postgres,
    GeoPackage
};

/// Unquoted, case-resolved SQL identifier. Quoting is the responsibility of
/// the dialect; the IR stores the final (already collision-resolved,
/// lower-cased) name produced by the mapping layer.
class SqlIdentifier final {
public:
    SqlIdentifier() = default;
    explicit SqlIdentifier(std::string name) : name_(std::move(name)) {}

    const std::string& name() const noexcept { return name_; }
    bool empty() const noexcept { return name_.empty(); }

    friend bool operator==(const SqlIdentifier& left,
                           const SqlIdentifier& right) {
        return left.name_ == right.name_;
    }
    friend bool operator!=(const SqlIdentifier& left,
                           const SqlIdentifier& right) {
        return !(left == right);
    }
    friend bool operator<(const SqlIdentifier& left,
                          const SqlIdentifier& right) {
        return left.name_ < right.name_;
    }

private:
    std::string name_;
};

struct Column final {
    SqlIdentifier name;
    DataType type = TextType{};
    bool nullable = true;
    /// Auto-generated integer key. PostgreSQL: bigint plus a default
    /// nextval('t_ili2db_seq') (Java-compatible shared sequence, see
    /// SchemaLowerer); SQLite/GeoPackage: INTEGER PRIMARY KEY AUTOINCREMENT.
    bool autoIncrement = false;
    std::optional<std::string> defaultExpression;
    std::optional<std::string> comment;
};

struct PrimaryKey final {
    std::optional<std::string> name;
    std::vector<SqlIdentifier> columns;
};

struct ForeignKey final {
    std::string name;
    std::vector<SqlIdentifier> columns;
    SqlIdentifier referencedTable;
    std::vector<SqlIdentifier> referencedColumns;
};

struct UniqueConstraint final {
    std::string name;
    std::vector<SqlIdentifier> columns;
};

struct CheckConstraint final {
    std::string name;
    std::string expression;
};

enum class IndexKind {
    Btree,
    /// Spatial index: GiST over a geometry column in PostgreSQL
    /// (05-database-backends.md §5.7).
    Spatial
};

struct Index final {
    std::string name;
    std::vector<SqlIdentifier> columns;
    bool unique = false;
    IndexKind kind = IndexKind::Btree;
};

struct Table final {
    /// Mapping identity of user tables; metadata tables have none.
    std::optional<mapping::TableId> mappingId;
    SqlIdentifier name;
    std::vector<Column> columns;
    PrimaryKey primaryKey;
    std::vector<ForeignKey> foreignKeys;
    std::vector<UniqueConstraint> uniques;
    std::vector<CheckConstraint> checks;
    std::vector<Index> indexes;
    std::optional<std::string> comment;
};

struct Sequence final {
    SqlIdentifier name;
};

struct Schema final {
    std::optional<std::string> name;
    std::vector<Table> tables;
    std::vector<Sequence> sequences;
};

} // namespace schema
} // namespace ili2db
