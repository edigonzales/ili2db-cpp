#pragma once

// StructureRowEncoder — structure instances to structure-table rows
// (04 §11). Pure: works from the MappingCatalog; sql ids come from the
// injected IdGenerator. Recursion follows the mapping (never the data),
// so pathological model cycles fail closed. Internal references inside
// structures resolve/defer like top-level references.

#include "ili2db/transfer/DeferredReferenceQueue.h"
#include "ili2db/transfer/GeometryBridge.h"
#include "ili2db/transfer/GeometryValueBinder.h"
#include "ili2db/transfer/IdentityMap.h"
#include "ili2db/transfer/ImportTypes.h"
#include "ili2db/transfer/ValueCodec.h"

#include "ili2db/mapping/MappingCatalog.h"

#include "iox/IomObject.h"

#include <vector>

namespace ili2db {
namespace transfer {

class IdGenerator;

class StructureRowEncoder final {
public:
    StructureRowEncoder(const mapping::MappingCatalog& catalog,
                        const ValueCodec& codec,
                        IdGenerator& idGenerator,
                        const IdentityMap& identities,
                        DeferredReferenceQueue& deferred,
                        GeometryBridge& geometryBridge,
                        GeometryValueBinder& geometryBinder);

    /// Encodes every instance of the structure attribute `mapping` of
    /// `owner` plus all nested structures/collections recursively. Rows
    /// are appended depth-first so a parent row always precedes its
    /// children (FK order).
    void encode(const iox::IomObject& owner,
                const mapping::StructureMapping& mapping,
                std::int64_t parentSqlId,
                const ImportContext& context,
                std::vector<RowMutation>& out) const;

private:
    void encodeRow(const iox::IomObject& structure,
                   const mapping::StructureMapping& mapping,
                   std::int64_t parentSqlId,
                   std::optional<std::int64_t> sequence,
                   const ImportContext& context,
                   std::vector<RowMutation>& out) const;

    const mapping::MappingCatalog& catalog_;
    const ValueCodec& codec_;
    IdGenerator& idGenerator_;
    const IdentityMap& identities_;
    DeferredReferenceQueue& deferred_;
    GeometryBridge& geometryBridge_;
    GeometryValueBinder& geometryBinder_;
};

} // namespace transfer
} // namespace ili2db
