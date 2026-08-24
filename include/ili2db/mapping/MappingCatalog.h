#pragma once

// MappingCatalog — the persistable runtime view of a mapping
// (08-class-and-api-specification.md §C.28, 02-architecture.md §4.3).
//
// For a newly created schema the catalog is produced directly from the
// RelationalModel. When working against an existing database the metadata
// reader reconstructs it from persisted T_ILI2DB_* rows (phase 7).
//
// The catalog owns its RelationalModel by value; RelationalModel is
// immutable after planning (02-architecture.md §4.2), so lookups are plain
// reads without shared state.

#include "ili2db/mapping/RelationalModel.h"

#include "ili2db/model/Ids.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ili2db {
namespace mapping {

class MappingCatalog final {
public:
    static MappingCatalog fromRelationalModel(const RelationalModel& model);

    const RelationalModel& relationalModel() const noexcept { return model_; }

    const ClassMapping& classByIliName(std::string_view fqn) const;
    const ClassMapping& classById(model::ClassId classId) const;
    const TableMapping& table(TableId tableId) const;

    /// Property mappings of one class, including inherited ones, in stable
    /// table-chain order (root to leaf).
    const std::vector<PropertyMapping>& properties(model::ClassId) const;

    const MetadataPlan& metadataPlan() const noexcept;

    std::string profile() const;
    std::string fingerprint() const;

private:
    explicit MappingCatalog(RelationalModel model)
        : model_(std::move(model)) {}

    RelationalModel model_;
    std::map<model::ClassId, std::vector<PropertyMapping>>
        propertiesByClass_;
};

} // namespace mapping
} // namespace ili2db
