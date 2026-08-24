#pragma once

// ValueCodec — converts between IOM lexemes and db::DbValue
// (04-transfer-import-export.md §10, 08-class-and-api-specification.md
// §G.42).
//
// MUST: strict booleans, integer overflow checks, lossless decimals, local
// UUID normalization, deterministic date/time handling. No ilivalidator
// dependency. Nullability is expressed via std::optional, never by an
// empty string.

#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/MappingCatalog.h"

#include <optional>
#include <string>
#include <string_view>

namespace ili2db {
namespace transfer {

class ValueCodec final {
public:
    /// The catalog supplies the physical column kind for int32/int64 and
    /// decimal decisions.
    explicit ValueCodec(const mapping::MappingCatalog& catalog)
        : catalog_(catalog) {}

    db::DbValue decodePrimitive(std::string_view lexical,
                                const mapping::ScalarMapping& mapping) const;

    /// Column-based variant used by collection value columns (which have
    /// no ScalarMapping of their own).
    db::DbValue decodeColumn(std::string_view lexical,
                             const mapping::ColumnMapping& column) const;

    std::optional<db::DbValue> decodeOptionalPrimitive(
        std::optional<std::string_view> lexical,
        const mapping::ScalarMapping& mapping) const;

    /// Strict UUID validation plus normalization to lower-case canonical
    /// form (04 §10); throws TransferError on malformed input.
    static std::string normalizeUuid(std::string_view text);

    /// Inverse direction (export, phase 7): DbValue back to the XTF
    /// lexical form.
    std::string encodePrimitive(const db::DbValue& value,
                                const mapping::ScalarMapping& mapping) const;

private:
    const mapping::MappingCatalog& catalog_;
};

} // namespace transfer
} // namespace ili2db
