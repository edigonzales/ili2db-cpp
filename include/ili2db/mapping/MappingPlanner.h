#pragma once

// MappingPlanner — deterministic model -> relational mapping
// (08-class-and-api-specification.md §C.26, 02-architecture.md §6).
//
// The planner is a pure orchestration component: no database connection, no
// XTF I/O (02-architecture.md §3.2). Equal model input plus equal options
// yield a byte-identical canonical RelationalModel.

#include "ili2db/mapping/BackendCapabilities.h"
#include "ili2db/mapping/MappingOptions.h"
#include "ili2db/mapping/RelationalModel.h"

namespace ili2db {
namespace model {
class ModelView;
}

namespace mapping {

class MappingPlanner final {
public:
    MappingPlanner(const model::ModelView& view,
                   MappingOptions options,
                   BackendCapabilities capabilities);

    RelationalModel plan() const;

private:
    const model::ModelView& view_;
    MappingOptions options_;
    BackendCapabilities capabilities_;
};

} // namespace mapping
} // namespace ili2db
