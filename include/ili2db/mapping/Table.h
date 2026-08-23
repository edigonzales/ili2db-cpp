#pragma once

// Tables and class-level mappings of the relational IR
// (08-class-and-api-specification.md §C.18–C.22).

#include "ili2db/mapping/Column.h"
#include "ili2db/mapping/MappingIds.h"

#include "ili2db/model/Ids.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ili2db {
namespace mapping {

enum class TableKind {
    Object,
    Association,
    Structure,
    PrimitiveCollection,
    SecondaryGeometry,
    Metadata
};

struct ForeignKeyMapping final {
    std::string stableName;
    TableId sourceTable;
    std::vector<ColumnId> sourceColumns;
    TableId targetTable;
    std::vector<ColumnId> targetColumns;
};

struct IndexMapping final {
    std::string stableName;
    TableId table;
    std::vector<ColumnId> columns;
    bool unique = false;
    bool spatial = false;
};

struct ParentLinkMapping final {
    TableId parentTable;
    model::PropertyId ownerProperty;
    ColumnId parentIdColumn;
    std::optional<ColumnId> parentAttributeColumn;
    std::optional<ColumnId> parentTypeColumn;
    std::optional<ColumnId> sequenceColumn;
};

struct OidMapping final {
    ColumnId column;
    std::optional<model::DomainId> domain;
    bool uuid = false;
};

/// Simplified settings representation; typed class/attribute/table/column
/// records follow in phase 3 (08-class-and-api-specification.md §C.19).
struct MetadataPlan final {
    std::string profile;
    std::vector<std::pair<std::string, std::string>> settings;
};

struct TableMapping final {
    TableId id;
    std::string sqlName;
    TableKind kind = TableKind::Object;
    std::vector<ColumnMapping> columns;
    std::vector<ForeignKeyMapping> foreignKeys;
    std::vector<IndexMapping> indexes;
    std::optional<model::ClassId> mappedClass;
    std::optional<TableId> mainTable;

    const ColumnMapping& column(ColumnId columnId) const;
    std::optional<ColumnId> systemColumn(SystemColumnKind kind) const;
};

enum class ClassStorageStrategy {
    Superclass,
    Subclass,
    NewClass,
    NewAndSubclass
};

struct InheritanceMapping final {
    model::ClassId classId;
    ClassStorageStrategy strategy = ClassStorageStrategy::NewClass;
    std::optional<model::ClassId> baseClass;
    std::vector<TableId> tableChain;
    std::optional<std::string> discriminatorValue;
};

struct ClassMapping final {
    model::ClassId classId;
    TableId mainTable;
    InheritanceMapping inheritance;
    std::optional<OidMapping> oid;
    std::vector<PropertyMappingId> properties;
    bool topLevelTransferable = true;
};

} // namespace mapping
} // namespace ili2db
