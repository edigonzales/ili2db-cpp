#pragma once

// ObjectRowEncoder — top-level IOM object -> RowMutations
// (04 §9, 08 §G.48). The encoder is pure: no database access, no prepared
// statements. It works exclusively from the MappingCatalog.

#include "ili2db/transfer/GeometryBridge.h"
#include "ili2db/transfer/ImportTypes.h"
#include "ili2db/transfer/ValueCodec.h"

#include "ili2db/mapping/MappingCatalog.h"

#include "iox/IomObject.h"

#include <vector>

namespace ili2db {
namespace transfer {

class ObjectRowEncoder final {
public:
    ObjectRowEncoder(const mapping::MappingCatalog& catalog,
                     const ValueCodec& codec,
                     GeometryBridge& geometryBridge);

    /// Plans all rows of the inheritance table chain (root -> leaf, as FKs
    /// require, 04 §9) for one top-level object. Unsupported constructs
    /// fail closed with UnsupportedFeature until their sub-step lands.
    std::vector<RowMutation> encodeTopLevel(
        const iox::IomObject& object,
        const ObjectIdentity& identity,
        const ImportContext& context) const;

private:
    const mapping::MappingCatalog& catalog_;
    const ValueCodec& codec_;
    GeometryBridge& geometryBridge_;
};

} // namespace transfer
} // namespace ili2db
