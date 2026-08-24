#include "ili2db/transfer/DeferredReferenceQueue.h"

#include "ili2db/core/Error.h"

#include <string>
#include <utility>

namespace ili2db {
namespace transfer {

void DeferredReferenceQueue::add(DeferredReference reference) {
    pending_.push_back(std::move(reference));
}

std::size_t DeferredReferenceQueue::resolveAvailable(
    const IdentityMap& identities, ReferenceUpdater& updater) {
    std::size_t resolved = 0;
    std::deque<DeferredReference> stillPending;
    while (!pending_.empty()) {
        DeferredReference reference = std::move(pending_.front());
        pending_.pop_front();
        const auto target = identities.find(reference.target);
        if (target.has_value()) {
            updater.update(reference, *target);
            ++resolved;
        } else {
            stillPending.push_back(std::move(reference));
        }
    }
    pending_ = std::move(stillPending);
    return resolved;
}

void DeferredReferenceQueue::resolveAllOrThrow(
    const IdentityMap& identities, ReferenceUpdater& updater) {
    resolveAvailable(identities, updater);
    if (!pending_.empty()) {
        const DeferredReference& unresolved = pending_.front();
        ErrorContext context;
        context.iliTid = unresolved.target.iliTid;
        if (unresolved.target.basketId.has_value()) {
            context.basketId = *unresolved.target.basketId;
        }
        throw Ili2dbError(
            ErrorCode::ReferenceResolutionError,
            "unresolved reference to TID '" + unresolved.target.iliTid + "'",
            std::move(context));
    }
}

} // namespace transfer
} // namespace ili2db
