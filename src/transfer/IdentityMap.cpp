#include "ili2db/transfer/IdentityMap.h"

#include "ili2db/core/Error.h"

#include <string>
#include <utility>

namespace ili2db {
namespace transfer {

bool IdentityMap::add(IdentityKey key, ObjectIdentity identity) {
    if (entries_.find(key) != entries_.end()) {
        ErrorContext context;
        context.iliTid = key.iliTid;
        if (key.basketId.has_value()) {
            context.basketId = *key.basketId;
        }
        throw Ili2dbError(ErrorCode::TransferError,
                          "duplicate transfer id '" + key.iliTid + "'",
                          std::move(context));
    }
    entries_.emplace(std::move(key), std::move(identity));
    return true;
}

std::optional<ObjectIdentity> IdentityMap::find(
    const IdentityKey& key) const {
    const auto entry = entries_.find(key);
    if (entry == entries_.end()) {
        return std::nullopt;
    }
    return entry->second;
}

} // namespace transfer
} // namespace ili2db
