#pragma once

// IdentityMap — TID -> ObjectIdentity resolution for internal references
// (04 §13.1, 08 §G.43/§G.44). Keys include the basket id because TIDs are
// only unique per basket in the general case; the transfer-wide scope of
// the pinned profile makes the basket part harmless for exact matches.

#include "ili2db/transfer/ImportTypes.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>

namespace ili2db {
namespace transfer {

struct IdentityKey final {
    std::optional<std::string> basketId;
    std::string iliTid;

    bool operator==(const IdentityKey& other) const noexcept {
        return basketId == other.basketId && iliTid == other.iliTid;
    }
};

} // namespace transfer
} // namespace ili2db

namespace std {
template <>
struct hash<::ili2db::transfer::IdentityKey> {
    std::size_t operator()(
        const ::ili2db::transfer::IdentityKey& key) const noexcept {
        std::size_t seed = std::hash<std::string>{}(key.iliTid);
        if (key.basketId.has_value()) {
            seed ^= std::hash<std::string>{}(*key.basketId) + 0x9e3779b9U +
                    (seed << 6) + (seed >> 2);
        }
        return seed;
    }
};
} // namespace std

namespace ili2db {
namespace transfer {

class IdentityMap final {
public:
    /// Registers an identity. Duplicate TID (same key) is a transfer
    /// error (08 §G.44).
    bool add(IdentityKey key, ObjectIdentity identity);

    std::optional<ObjectIdentity> find(const IdentityKey& key) const;

    std::size_t size() const noexcept { return entries_.size(); }

private:
    std::unordered_map<IdentityKey, ObjectIdentity> entries_;
};

} // namespace transfer
} // namespace ili2db
