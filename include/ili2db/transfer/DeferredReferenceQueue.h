#pragma once

// DeferredReferenceQueue — unresolved internal references waiting for
// their target identity (04 §13.2, 08 §G.45/§G.46). Internal references
// insert NULL first and are patched by UPDATE once the target TID has
// been imported; unresolved references at transfer end are a hard error
// (resolveAllOrThrow).

#include "ili2db/transfer/IdentityMap.h"
#include "ili2db/transfer/ImportTypes.h"

#include "ili2db/mapping/MappingIds.h"

#include <cstddef>
#include <deque>

namespace ili2db {
namespace transfer {

struct DeferredReference final {
    mapping::TableId table;
    mapping::ColumnId column;
    std::int64_t sourceSqlId = 0;
    IdentityKey target;
    mapping::PropertyMappingId referenceMapping;
};

class ReferenceUpdater {
public:
    virtual ~ReferenceUpdater() = default;

    virtual void update(const DeferredReference& reference,
                        const ObjectIdentity& target) = 0;
};

class DeferredReferenceQueue final {
public:
    void add(DeferredReference reference);

    /// Patches every reference whose target is now known; returns the
    /// number of resolved references.
    std::size_t resolveAvailable(const IdentityMap& identities,
                                 ReferenceUpdater& updater);

    /// Patches or fails: throws TransferError with the first unresolved
    /// TID (04 §13.2).
    void resolveAllOrThrow(const IdentityMap& identities,
                           ReferenceUpdater& updater);

    std::size_t size() const noexcept { return pending_.size(); }

private:
    std::deque<DeferredReference> pending_;
};

} // namespace transfer
} // namespace ili2db
