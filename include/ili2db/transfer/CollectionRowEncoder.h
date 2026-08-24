#pragma once

// CollectionRowEncoder — primitive/reference BAG/LIST values to secondary
// collection-table rows (04 §12). Pure: works from the MappingCatalog;
// sql ids come from the injected IdGenerator. Internal reference elements
// resolve against the IdentityMap and defer through the
// DeferredReferenceQueue. LIST positions are 0-based per the profile
// decision fixed in tests.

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

class CollectionRowEncoder final {
public:
    CollectionRowEncoder(const mapping::MappingCatalog& catalog,
                         const ValueCodec& codec,
                         IdGenerator& idGenerator,
                         const IdentityMap& identities,
                         DeferredReferenceQueue& deferred);

    void encode(const iox::IomObject& owner,
                const mapping::CollectionMapping& mapping,
                std::int64_t parentSqlId,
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
