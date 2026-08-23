#pragma once

// Stable, hashable, serializable IDs for model elements
// (08-class-and-api-specification.md §B.4).
//
// ID values are canonical fully qualified names. They are stable across
// processes and compilations of the same model content and carry no
// pointers or addresses. If performance ever requires integer handles, the
// FQN string remains the serialization/stability contract.

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace ili2db {
namespace model {

#define ILI2DB_MODEL_ID_TYPE(TypeName)                                         \
    struct TypeName final {                                                    \
        std::string value;                                                     \
        TypeName() = default;                                                  \
        explicit TypeName(std::string qualifiedName)                           \
            : value(std::move(qualifiedName)) {}                               \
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

ILI2DB_MODEL_ID_TYPE(ModelId)
ILI2DB_MODEL_ID_TYPE(TopicId)
ILI2DB_MODEL_ID_TYPE(ClassId)
ILI2DB_MODEL_ID_TYPE(PropertyId)
ILI2DB_MODEL_ID_TYPE(DomainId)

#undef ILI2DB_MODEL_ID_TYPE

} // namespace model
} // namespace ili2db

// std::hash support (08-class-and-api-specification.md: "hashbar").
#define ILI2DB_MODEL_ID_HASH(TypeName)                                         \
    namespace std {                                                            \
    template <>                                                                \
    struct hash<::ili2db::model::TypeName> {                                   \
        std::size_t operator()(                                                \
            const ::ili2db::model::TypeName& id) const noexcept {              \
            return std::hash<std::string>{}(id.value);                         \
        }                                                                      \
    };                                                                         \
    }

ILI2DB_MODEL_ID_HASH(ModelId)
ILI2DB_MODEL_ID_HASH(TopicId)
ILI2DB_MODEL_ID_HASH(ClassId)
ILI2DB_MODEL_ID_HASH(PropertyId)
ILI2DB_MODEL_ID_HASH(DomainId)

#undef ILI2DB_MODEL_ID_HASH
