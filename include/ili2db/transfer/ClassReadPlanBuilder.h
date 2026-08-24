#pragma once

// ClassReadPlanBuilder — deterministic per-class read plans
// (04 §19, 08 §G.52). Explicit column bindings only (no SELECT *);
// inheritance chains join over t_id; geometry columns are selected via
// the backend's WKB accessor.

#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/schema/SqlDialect.h"

#include <string>
#include <vector>

namespace ili2db {
namespace transfer {

struct ResultColumnBinding final {
    mapping::TableId table;
    mapping::ColumnId column;
};

struct ClassReadPlan final {
    model::ClassId classId;
    std::vector<mapping::TableId> tableChain;
    std::string sql;
    std::vector<ResultColumnBinding> bindings;
};

class ClassReadPlanBuilder final {
public:
    ClassReadPlan build(const mapping::ClassMapping& classMapping,
                        const mapping::MappingCatalog& catalog,
                        const schema::SqlDialect& dialect) const;
};

} // namespace transfer
} // namespace ili2db
