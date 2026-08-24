#include "ili2db/mapping/MappingCatalog.h"

#include "ili2db/core/Error.h"

#include <set>
#include <string>
#include <type_traits>
#include <utility>

namespace ili2db {
namespace mapping {

namespace {

[[noreturn]] void catalogError(const std::string& message) {
    throw Ili2dbError(ErrorCode::MappingInvariantViolation, message);
}

} // namespace

MappingCatalog MappingCatalog::fromRelationalModel(
    const RelationalModel& model) {
    MappingCatalog catalog(model);

    const auto idOf = [](const PropertyMapping& property) -> std::string {
        return std::visit(
            [](const auto& alternative) -> std::string {
                return alternative.id.value;
            },
            property);
    };
    const auto tableOf = [](const PropertyMapping& property) -> TableId {
        return std::visit(
            [](const auto& alternative) -> TableId {
                using T = std::decay_t<decltype(alternative)>;
                if constexpr (std::is_same_v<T, ReferenceMapping>) {
                    return alternative.sourceTable;
                } else {
                    return alternative.table;
                }
            },
            property);
    };

    for (const ClassMapping& mapping : model.classes()) {
        std::vector<PropertyMapping> properties;
        std::set<std::string> seen;
        // Table-chain order: root to leaf, so inherited properties come
        // before own ones, matching Java's column order convention.
        for (const TableId& tableId : mapping.inheritance.tableChain) {
            for (const PropertyMapping& property : model.properties()) {
                if (tableOf(property) == tableId &&
                    seen.insert(idOf(property)).second) {
                    properties.push_back(property);
                }
            }
        }
        catalog.propertiesByClass_.emplace(mapping.classId,
                                           std::move(properties));
    }
    return catalog;
}

const ClassMapping& MappingCatalog::classByIliName(
    std::string_view fqn) const {
    for (const ClassMapping& mapping : model_.classes()) {
        if (mapping.classId.value == fqn) {
            return mapping;
        }
    }
    catalogError("mapping catalog: unknown class FQN: " + std::string(fqn));
}

const ClassMapping& MappingCatalog::classById(model::ClassId classId) const {
    for (const ClassMapping& mapping : model_.classes()) {
        if (mapping.classId == classId) {
            return mapping;
        }
    }
    catalogError("mapping catalog: unknown class id: " + classId.value);
}

const TableMapping& MappingCatalog::table(TableId tableId) const {
    for (const TableMapping& mapping : model_.tables()) {
        if (mapping.id == tableId) {
            return mapping;
        }
    }
    catalogError("mapping catalog: unknown table id: " + tableId.value);
}

const std::vector<PropertyMapping>& MappingCatalog::properties(
    model::ClassId classId) const {
    const auto entry = propertiesByClass_.find(classId);
    if (entry == propertiesByClass_.end()) {
        catalogError("mapping catalog: unknown class id: " + classId.value);
    }
    return entry->second;
}

const MetadataPlan& MappingCatalog::metadataPlan() const noexcept {
    return model_.metadataPlan();
}

std::string MappingCatalog::profile() const { return model_.profile(); }

std::string MappingCatalog::fingerprint() const {
    return model_.fingerprint();
}

} // namespace mapping
} // namespace ili2db
