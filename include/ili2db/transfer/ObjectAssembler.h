#pragma once

// ObjectAssembler — database rows -> IOM objects (04 §21, 08 §G.54).
// Uses the property mapping visitor (never SQL column name switches):
// scalars via ValueCodec, references via ExportLookup, structures and
// collections recursively, geometries via GeometryBridge.

#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/transfer/ExportLookup.h"
#include "ili2db/transfer/ExportTypes.h"
#include "ili2db/transfer/GeometryBridge.h"
#include "ili2db/transfer/ValueCodec.h"

#include "iox/IomObject.h"

#include <cstdint>
#include <optional>
#include <string>

namespace ili2db {
namespace transfer {

class ObjectAssembler final {
public:
    ObjectAssembler(const mapping::MappingCatalog& catalog,
                    const ValueCodec& codec,
                    GeometryBridge& geometryBridge,
                    ExportLookup& lookup,
                    std::string currentBasketId,
                    iox::XtfVersion xtfVersion);

    iox::IomObject assemble(const ExportRow& row,
                            const mapping::ClassMapping& classMapping) const;

private:
    const db::DbValue& valueOf(const ExportRow& row,
                               mapping::TableId table,
                               mapping::ColumnId column) const;

    void assembleStructures(iox::IomObject& object,
                            const ExportRow& row,
                            const mapping::StructureMapping& structure) const;
    void assembleCollections(iox::IomObject& object,
                             const ExportRow& row,
                             const mapping::CollectionMapping& collection) const;
    void assembleEmbeddedAssociations(
        iox::IomObject& object, std::int64_t containerSqlId,
        const model::ClassId& containerClass) const;

    const mapping::MappingCatalog& catalog_;
    const ValueCodec& codec_;
    GeometryBridge& geometryBridge_;
    ExportLookup& lookup_;
    std::string basketId_;
    iox::XtfVersion xtfVersion_;
};

} // namespace transfer
} // namespace ili2db
