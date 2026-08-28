#include "ili2db/db/DbValue.h"

#include "ili2db/db/Connection.h"

#include <type_traits>

namespace ili2db {
namespace db {

const char* dbValueName(const DbValue& value) noexcept {
    return std::visit(
        [](const auto& alternative) -> const char* {
            using T = std::decay_t<decltype(alternative)>;
            if constexpr (std::is_same_v<T, Null>) {
                return "null";
            } else if constexpr (std::is_same_v<T, bool>) {
                return "bool";
            } else if constexpr (std::is_same_v<T, std::int32_t>) {
                return "int32";
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                return "int64";
            } else if constexpr (std::is_same_v<T, double>) {
                return "double";
            } else if constexpr (std::is_same_v<T, DecimalValue>) {
                return "decimal";
            } else if constexpr (std::is_same_v<T, std::string>) {
                return "text";
            } else if constexpr (std::is_same_v<T, Uuid>) {
                return "uuid";
            } else if constexpr (std::is_same_v<T, Bytes>) {
                return "bytes";
            } else if constexpr (std::is_same_v<T, DateValue>) {
                return "date";
            } else if constexpr (std::is_same_v<T, TimeValue>) {
                return "time";
            } else if constexpr (std::is_same_v<T, TimestampValue>) {
                return "timestamp";
            } else if constexpr (std::is_same_v<T, GeometryDbValue>) {
                return "geometry";
            } else {
                return "unknown";
            }
        },
        value);
}

void PreparedStatement::addBatch(const std::vector<DbValue>& params) {
    execute(params);
}

void PreparedStatement::flushBatch() {}

} // namespace db
} // namespace ili2db
