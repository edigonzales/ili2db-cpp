#pragma once

// Export row value: one database row read by the export plans, values
// keyed by mapping column id (04 §19: explicit bindings, no SELECT *).

#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/MappingIds.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace ili2db {
namespace transfer {

struct ExportRow final {
    std::int64_t sqlId = 0;
    std::vector<std::pair<mapping::ColumnId, db::DbValue>> values;
};

} // namespace transfer
} // namespace ili2db
