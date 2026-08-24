#pragma once

// ExportLookup — SQL-id -> transfer identity and secondary-table reads
// for the export pipeline (04 §22/§23, 08 §G.53).

#include "ili2db/db/Connection.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/schema/SqlDialect.h"
#include "ili2db/transfer/ExportTypes.h"
#include "ili2db/transfer/ImportTypes.h"

#include <optional>
#include <string>
#include <vector>

namespace ili2db {
namespace transfer {

class ExportLookup final {
public:
    ExportLookup(db::Connection& connection,
                 const mapping::MappingCatalog& catalog,
                 const schema::SqlDialect& dialect);

    /// TID of a referenced object; errors when the target row has no
    /// TID (04 §22).
    TransferIdentity targetIdentity(
        std::int64_t sqlId,
        const mapping::ReferenceMapping& reference);

    /// Structure rows of one parent object, ordered by t_seq/t_id
    /// (04 §23).
    std::vector<ExportRow> structureRows(
        std::int64_t parentSqlId,
        const mapping::StructureMapping& structure);

    /// Collection rows of one parent object, ordered by t_seq/t_id.
    std::vector<ExportRow> collectionRows(
        std::int64_t parentSqlId,
        const mapping::CollectionMapping& collection);

    /// Association rows whose embedded role points at the container
    /// object (04 §14.2, export side).
    std::vector<ExportRow> embeddedAssociationRows(
        std::int64_t containerSqlId,
        const mapping::ClassMapping& association,
        mapping::ColumnId embeddedRoleColumn);

private:
    db::Connection& connection_;
    const mapping::MappingCatalog& catalog_;
    const schema::SqlDialect& dialect_;
};

} // namespace transfer
} // namespace ili2db
