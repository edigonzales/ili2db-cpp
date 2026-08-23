#pragma once

// detail::RelationalModelBuilder — the only construction path for
// RelationalModel (besides MappingPlanner, which uses this builder
// internally). Tests use it to assemble validator negative cases.

#include "ili2db/mapping/BackendCapabilities.h"
#include "ili2db/mapping/PropertyMapping.h"
#include "ili2db/mapping/RelationalModel.h"
#include "ili2db/mapping/Table.h"

#include <string>
#include <utility>

namespace ili2db {
namespace mapping {
namespace detail {

class RelationalModelBuilder final {
public:
    RelationalModelBuilder(std::string profile,
                           BackendCapabilities capabilities)
        : model_(std::move(profile), std::move(capabilities)) {}

    void appendTable(TableMapping table) {
        model_.tables_.push_back(std::move(table));
    }

    void appendClass(ClassMapping classMapping) {
        model_.classes_.push_back(std::move(classMapping));
    }

    void appendProperty(PropertyMapping propertyMapping) {
        model_.properties_.push_back(std::move(propertyMapping));
    }

    void setMetadataPlan(MetadataPlan plan) {
        model_.metadataPlan_ = std::move(plan);
    }

    RelationalModel finish() && { return std::move(model_); }

private:
    RelationalModel model_;
};

} // namespace detail
} // namespace mapping
} // namespace ili2db
