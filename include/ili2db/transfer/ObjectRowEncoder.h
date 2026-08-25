#pragma once

// ObjectRowEncoder — top-level IOM object -> RowMutations
// (04 §9, 08 §G.48). The encoder is pure: no database access, no prepared
// statements. It works exclusively from the MappingCatalog; sql ids for
// structure/collection rows come from the injected IdGenerator. Internal
// references resolve against the IdentityMap and are deferred through the
// DeferredReferenceQueue when the target has not been imported yet.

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

class ObjectRowEncoder final {
public:
    ObjectRowEncoder(const mapping::MappingCatalog& catalog,
                     const ValueCodec& codec,
                     GeometryBridge& geometryBridge,
                     GeometryValueBinder& geometryBinder,
                     IdGenerator& idGenerator,
                     const IdentityMap& identities,
                     DeferredReferenceQueue& deferred);

    /// Plans all rows of the inheritance table chain (root -> leaf, as FKs
    /// require, 04 §9) plus structure and collection rows for one
    /// top-level object. Unsupported constructs fail closed with
    /// UnsupportedFeature until their sub-step lands.
    std::vector<RowMutation> encodeTopLevel(
        const iox::IomObject& object,
        const ObjectIdentity& identity,
        const ImportContext& context) const;

private:
    const mapping::MappingCatalog& catalog_;
    const ValueCodec& codec_;
    GeometryBridge& geometryBridge_;
    GeometryValueBinder& geometryBinder_;
    IdGenerator& idGenerator_;
    const IdentityMap& identities_;
    DeferredReferenceQueue& deferred_;
};

} // namespace transfer
} // namespace ili2db
