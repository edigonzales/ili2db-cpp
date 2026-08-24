#pragma once

// Transfer value types (08-class-and-api-specification.md §G.41,
// 04-transfer-import-export.md). Plain data structures exchanged between
// the import/export machinery and the database layer.

#include "ili2db/core/Bytes.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/MappingIds.h"

#include "ili2db/model/Ids.h"

#include "iox/Events.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ili2db {
namespace transfer {

/// Relational identity of one imported INTERLIS object. `sqlId` is
/// allocated once per INTERLIS object and reused for every row of its
/// inheritance table chain (04-transfer-import-export.md §7).
struct ObjectIdentity final {
    std::int64_t sqlId = 0;
    std::optional<std::string> iliTid;
    model::ClassId concreteClass;
    std::int64_t basketSqlId = 0;
};

/// Basket context of the object currently being imported
/// (04-transfer-import-export.md §5).
struct ImportContext final {
    std::int64_t datasetSqlId = 0;
    std::int64_t basketSqlId = 0;
    std::string basketId;
    std::string topic;
};

/// Canonical internal geometry representation: WKB (ISO/SQL-MM, lossless
/// for arcs) plus the SRID the value is stored under.
struct GeometryValue final {
    Bytes wkb;
    int srid = 0;
    int dimension = 2;
};

/// One column value of a planned row mutation
/// (08-class-and-api-specification.md §G.41).
using BoundColumnValue = std::pair<mapping::ColumnId, db::DbValue>;

enum class MutationKind {
    Insert
};

/// Planned row mutation produced by the row encoders and executed through
/// the StatementCache (04-transfer-import-export.md §9).
struct RowMutation final {
    mapping::TableId table;
    MutationKind kind = MutationKind::Insert;
    std::vector<BoundColumnValue> values;
};

/// Transfer identity (TID + class) used for reference resolution.
struct TransferIdentity final {
    std::string iliTid;
    model::ClassId classId;
    /// Basket of the target object; set when known (references across
    /// baskets carry an explicit BID in the transfer).
    std::optional<std::string> basketId;
};

struct ImportOptions final {
    std::optional<std::string> datasetName;
    bool importTransferIds = true;
};

struct ImportReport final {
    std::uint64_t baskets = 0;
    std::uint64_t objects = 0;
    std::uint64_t structureRows = 0;
    std::uint64_t collectionRows = 0;
    std::uint64_t associationRows = 0;
    std::uint64_t deferredReferences = 0;
    std::chrono::milliseconds duration{0};
};

struct ExportOptions final {
    std::optional<std::string> datasetName;
    iox::XtfVersion xtfVersion = iox::XtfVersion::V23;
};

struct ExportReport final {
    std::uint64_t baskets = 0;
    std::uint64_t objects = 0;
    std::chrono::milliseconds duration{0};
};

} // namespace transfer
} // namespace ili2db
