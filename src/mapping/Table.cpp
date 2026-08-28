#include "ili2db/mapping/Table.h"

#include "ili2db/core/Error.h"

#include <string>
#include <utility>

namespace ili2db {
namespace mapping {

const ColumnMapping& TableMapping::column(ColumnId columnId) const {
    for (const ColumnMapping& candidate : columns) {
        if (candidate.id == columnId) {
            return candidate;
        }
    }
    ErrorContext context;
    context.table = sqlName;
    throw Ili2dbError(ErrorCode::InvalidArgument,
                      "unknown column id '" + columnId.value +
                          "' in table '" + sqlName + "'",
                      std::move(context));
}

std::optional<ColumnId> TableMapping::systemColumn(
    SystemColumnKind columnKind) const {
    for (const ColumnMapping& candidate : columns) {
        const auto* source =
            std::get_if<SystemColumnSource>(&candidate.source);
        if (source != nullptr && source->kind == columnKind) {
            return candidate.id;
        }
    }
    return std::nullopt;
}

} // namespace mapping
} // namespace ili2db
