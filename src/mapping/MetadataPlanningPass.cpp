#include "PassHelpers.h"
#include "PlannerState.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace ili2db {
namespace mapping {

namespace {

const char* strategyName(ClassStorageStrategy strategy) {
    switch (strategy) {
    case ClassStorageStrategy::Superclass:
        return "superclass";
    case ClassStorageStrategy::Subclass:
        return "subclass";
    case ClassStorageStrategy::NewClass:
        return "newClass";
    case ClassStorageStrategy::NewAndSubclass:
        return "newAndSubclass";
    }
    return "newClass";
}

} // namespace

// ---------------------------------------------------------------------------
// MetadataPlanningPass: persistable description of every mapping decision
// (profile/settings plus class/attribute name records and inheritance
// entries, 3E).
// ---------------------------------------------------------------------------
void MetadataPlanningPass::run(PlannerState& state) {
    state.metadataPlan.profile = kSupportedProfile;
    const MappingOptions& options = state.options;
    std::vector<std::pair<std::string, std::string>> settings;
    settings.emplace_back("arcStorage", "PreserveCurves");
    settings.emplace_back("createForeignKeys",
                          options.createForeignKeys ? "true" : "false");
    settings.emplace_back("createForeignKeyIndexes",
                          options.createForeignKeyIndexes ? "true" : "false");
    settings.emplace_back("inheritance", "Smart2V1");
    settings.emplace_back("persistBasket",
                          options.persistBasket ? "true" : "false");
    settings.emplace_back("persistDataset",
                          options.persistDataset ? "true" : "false");
    settings.emplace_back("persistTransferIds",
                          options.persistTransferIds ? "true" : "false");
    if (options.defaultCrs.has_value()) {
        settings.emplace_back(
            "defaultCrs",
            options.defaultCrs->authority + ":" +
                std::to_string(options.defaultCrs->code));
    }
    std::sort(settings.begin(), settings.end());
    state.metadataPlan.settings = std::move(settings);

    // Class name records: every table-carrying class.
    for (const TableMapping& table : state.tables) {
        if (!table.mappedClass.has_value()) {
            continue;
        }
        MetadataPlan::ClassNameEntry entry;
        entry.iliName = table.mappedClass->value;
        entry.sqlName = table.sqlName;
        state.metadataPlan.classNames.push_back(std::move(entry));
    }

    // Attribute name records: every property column (scalar + reference).
    for (const TableMapping& table : state.tables) {
        for (const ColumnMapping& column : table.columns) {
            if (!std::holds_alternative<PropertyColumnSource>(
                    column.source)) {
                continue;
            }
            const auto& source =
                std::get<PropertyColumnSource>(column.source);
            if (source.path.segments.empty()) {
                continue;
            }
            const PropertyPathSegment& segment =
                source.path.segments.front();
            if (segment.kind != PathSegmentKind::Property) {
                continue;
            }
            MetadataPlan::AttributeNameEntry entry;
            entry.iliName = segment.property.value;
            entry.ownerSqlTable = table.sqlName;
            entry.sqlName = column.sqlName;
            state.metadataPlan.attributeNames.push_back(std::move(entry));
        }
    }
    std::sort(state.metadataPlan.attributeNames.begin(),
              state.metadataPlan.attributeNames.end(),
              [](const auto& left, const auto& right) {
                  return std::tie(left.iliName, left.ownerSqlTable,
                                  left.sqlName) <
                         std::tie(right.iliName, right.ownerSqlTable,
                                  right.sqlName);
              });

    // Inheritance entries for every class mapping (incl. abstract).
    for (const ClassMapping& classMapping : state.classMappings) {
        MetadataPlan::InheritanceEntry entry;
        entry.classIliName = classMapping.classId.value;
        entry.strategy =
            strategyName(classMapping.inheritance.strategy);
        if (classMapping.inheritance.baseClass.has_value()) {
            entry.baseClass = classMapping.inheritance.baseClass->value;
        }
        for (const TableId& table : classMapping.inheritance.tableChain) {
            entry.tableChain.push_back(table.value);
        }
        entry.discriminatorValue =
            classMapping.inheritance.discriminatorValue;
        state.metadataPlan.inheritance.push_back(std::move(entry));
    }
    std::sort(state.metadataPlan.inheritance.begin(),
              state.metadataPlan.inheritance.end(),
              [](const auto& left, const auto& right) {
                  return left.classIliName < right.classIliName;
              });
}

} // namespace mapping
} // namespace ili2db
