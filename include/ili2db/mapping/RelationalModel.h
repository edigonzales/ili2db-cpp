#pragma once

// RelationalModel — immutable result of the mapping planner
// (08-class-and-api-specification.md §C.24, 02-architecture.md §4.2).
//
// After MappingPlanner::plan() the model is logically immutable: it holds
// only IDs and values (no planner temporaries, no connection handles, no
// prepared statements) and serializes canonically. Construction is only
// possible through the planner or the internal detail::RelationalModelBuilder.

#include "ili2db/mapping/BackendCapabilities.h"
#include "ili2db/mapping/MappingIds.h"
#include "ili2db/mapping/PropertyMapping.h"
#include "ili2db/mapping/Table.h"

#include "ili2db/model/Ids.h"

#include <string>
#include <vector>

namespace ili2db {
namespace mapping {

namespace detail {
class RelationalModelBuilder;
}

class RelationalModel final {
public:
    const std::string& profile() const noexcept;
    const BackendCapabilities& capabilities() const noexcept;

    const std::vector<TableMapping>& tables() const noexcept;
    const std::vector<ClassMapping>& classes() const noexcept;
    const std::vector<PropertyMapping>& properties() const noexcept;

    const TableMapping& table(TableId tableId) const;
    const ClassMapping& classMapping(model::ClassId classId) const;
    const PropertyMapping& propertyMapping(PropertyMappingId id) const;

    const MetadataPlan& metadataPlan() const noexcept;
    std::string canonicalJson() const;
    /// Stable, platform-independent fingerprint of the canonical JSON
    /// (FNV-1a 64 over the serialized bytes, hex encoded).
    std::string fingerprint() const;

private:
    friend class detail::RelationalModelBuilder;

    RelationalModel(std::string profile, BackendCapabilities capabilities)
        : profile_(std::move(profile)),
          capabilities_(std::move(capabilities)) {}

    std::string profile_;
    BackendCapabilities capabilities_;
    std::vector<TableMapping> tables_;
    std::vector<ClassMapping> classes_;
    std::vector<PropertyMapping> properties_;
    MetadataPlan metadataPlan_;
};

} // namespace mapping
} // namespace ili2db
