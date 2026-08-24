#pragma once

// AssociationRowEncoder — embedded association links (04 §14.2): the
// association object arrives as an attribute of the container object
// (transfer-side embedding) while owning its own table (association with
// attributes). Standalone association objects take the normal object
// path. Own isolated tests; no special cases inside the generic
// reference code.

#include "ili2db/transfer/DeferredReferenceQueue.h"
#include "ili2db/transfer/IdentityMap.h"
#include "ili2db/transfer/ImportTypes.h"
#include "ili2db/transfer/ValueCodec.h"

#include "ili2db/mapping/MappingCatalog.h"

#include "iox/IomObject.h"

#include <vector>

namespace ili2db {
namespace transfer {

class IdGenerator;

class AssociationRowEncoder final {
public:
    AssociationRowEncoder(const mapping::MappingCatalog& catalog,
                          const ValueCodec& codec,
                          IdGenerator& idGenerator,
                          const IdentityMap& identities,
                          DeferredReferenceQueue& deferred);

    /// Encodes the embedded association rows of one container object
    /// whose mapping table is an association table.
    void encode(const iox::IomObject& container,
                const mapping::ClassMapping& association,
                const ObjectIdentity& containerIdentity,
                const ImportContext& context,
                std::vector<RowMutation>& out) const;

private:
    const mapping::MappingCatalog& catalog_;
    const ValueCodec& codec_;
    IdGenerator& idGenerator_;
    const IdentityMap& identities_;
    DeferredReferenceQueue& deferred_;
};

} // namespace transfer
} // namespace ili2db
