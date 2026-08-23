#pragma once

// Mapping IDs are fachlich stable and strictly separated from SQL names
// (08-class-and-api-specification.md §C.13). Values are deterministic
// strings derived from model FQNs and system column names, never from
// runtime state or pointer addresses.

#include <string>
#include <utility>

namespace ili2db {
namespace mapping {

#define ILI2DB_MAPPING_ID_TYPE(TypeName)                                       \
    struct TypeName final {                                                    \
        std::string value;                                                     \
        TypeName() = default;                                                  \
        explicit TypeName(std::string id) : value(std::move(id)) {}            \
        friend bool operator==(const TypeName& left,                           \
                               const TypeName& right) noexcept {               \
            return left.value == right.value;                                  \
        }                                                                      \
        friend bool operator!=(const TypeName& left,                           \
                               const TypeName& right) noexcept {               \
            return !(left == right);                                           \
        }                                                                      \
        friend bool operator<(const TypeName& left,                            \
                              const TypeName& right) noexcept {                \
            return left.value < right.value;                                   \
        }                                                                      \
    };

ILI2DB_MAPPING_ID_TYPE(TableId)
ILI2DB_MAPPING_ID_TYPE(ColumnId)
ILI2DB_MAPPING_ID_TYPE(PropertyMappingId)

#undef ILI2DB_MAPPING_ID_TYPE

} // namespace mapping
} // namespace ili2db
