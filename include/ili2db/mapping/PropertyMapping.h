#pragma once

// Property-level mappings of the relational IR
// (08-class-and-api-specification.md §C.23).

#include "ili2db/mapping/Column.h"
#include "ili2db/mapping/MappingIds.h"
#include "ili2db/mapping/MappingOptions.h"
#include "ili2db/mapping/PropertyPath.h"
#include "ili2db/mapping/Table.h"

#include "ili2db/model/Ids.h"
#include "ili2db/model/Types.h"

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace ili2db {
namespace mapping {

struct ScalarMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    PropertyPath path;
    TableId table;
    ColumnId column;
    model::ScalarKind scalarKind = model::ScalarKind::Unknown;
};

struct CollectionMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    TableId table;
    ColumnId rowIdColumn;
    ColumnId parentIdColumn;
    ColumnId valueColumn;
    std::optional<ColumnId> sequenceColumn;
    bool ordered = false;
    /// True when the collection elements are REFERENCE TO values (2.4):
    /// single-target internal elements resolve to SQL ids, multi-target/
    /// external elements store the referenced TID lexically.
    bool referenceValues = false;
    /// External reference elements (REFERENCE TO ... EXTERNAL): lexically
    /// stored TIDs only; the single-target Int64 storage variant of the
    /// planner is rejected fail-closed on import (cross-dataset external
    /// collections are not in the MVP corpus).
    bool externalReferenceValues = false;
};

struct StructureMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    model::ClassId structureClass;
    TableId table;
    ParentLinkMapping parent;
    bool ordered = false;
};

enum class ReferenceStorage {
    InternalSqlId,
    ExternalIliTid
};

struct ReferenceTarget final {
    model::ClassId classId;
    TableId table;
};

struct ReferenceMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    TableId sourceTable;
    ColumnId valueColumn;
    ReferenceStorage storage = ReferenceStorage::InternalSqlId;
    std::vector<ReferenceTarget> targets;
    bool external = false;
    std::optional<ColumnId> orderColumn;
    /// Role strongness is preserved in the IR (03 §12.3); association
    /// strength for attribute references.
    model::RoleStrongness strongness = model::RoleStrongness::Association;
};

struct GeometryMapping final {
    PropertyMappingId id;
    model::PropertyId property;
    TableId table;
    ColumnId column;
    model::GeometryKind interlisKind = model::GeometryKind::Coord;
    StorageGeometryKind storageKind = StorageGeometryKind::Point;
    int dimension = 2;
    CrsBinding crs;
    ArcStorage arcStorage = ArcStorage::PreserveCurves;
    std::optional<double> arcTolerance;
};

using PropertyMapping = std::variant<ScalarMapping,
                                     CollectionMapping,
                                     StructureMapping,
                                     ReferenceMapping,
                                     GeometryMapping>;

} // namespace mapping
} // namespace ili2db
