#include "PassHelpers.h"
#include "PlannerState.h"

#include "ili2db/model/ModelView.h"

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace mapping {

namespace {

using model::ClassInfo;
using model::PropertyInfo;
using model::ReferenceInfo;
using model::RoleStrongness;

/// Adds an internal FK column for a reference/role column and registers
/// the FK (plus index) when enabled.
ColumnId addForeignKeyColumn(PlannerState& state, TableMapping& table,
                             const std::string& sqlName,
                             const std::string& sourceKey,
                             const TableId& targetTable,
                             const ColumnId& targetColumn, bool nullable) {
    ColumnMapping column;
    column.sqlName = state.registry.allocateColumn(table.id, sqlName,
                                                   sourceKey);
    column.id = ColumnId(columnIdValue(table.id.value, column.sqlName));
    column.logicalKind = LogicalColumnKind::Int64;
    column.source = ReferenceColumnSource{};
    column.nullable = nullable;
    const ColumnId columnId = column.id;
    table.columns.push_back(std::move(column));

    if (state.options.createForeignKeys) {
        ForeignKeyMapping foreignKey;
        foreignKey.stableName = table.sqlName + "_" + columnId.value;
        foreignKey.sourceTable = table.id;
        foreignKey.sourceColumns.push_back(columnId);
        foreignKey.targetTable = targetTable;
        foreignKey.targetColumns.push_back(targetColumn);
        table.foreignKeys.push_back(std::move(foreignKey));
    }
    if (state.options.createForeignKeyIndexes) {
        IndexMapping index;
        index.stableName = table.sqlName + "_" + columnId.value + "_idx";
        index.table = table.id;
        index.columns.push_back(columnId);
        table.indexes.push_back(std::move(index));
    }
    return columnId;
}

/// Adds an external TID column (varchar, no FK).
ColumnId addExternalColumn(PlannerState& state, TableMapping& table,
                           const std::string& sqlName,
                           const std::string& sourceKey, bool nullable) {
    ColumnMapping column;
    column.sqlName = state.registry.allocateColumn(table.id, sqlName,
                                                   sourceKey);
    column.id = ColumnId(columnIdValue(table.id.value, column.sqlName));
    column.logicalKind = LogicalColumnKind::String;
    column.maxLength = 255;
    column.source = ReferenceColumnSource{};
    column.nullable = nullable;
    const ColumnId columnId = column.id;
    table.columns.push_back(std::move(column));
    return columnId;
}

/// T_Id of a target table (the shared-id primary key all object tables use).
ColumnId targetPrimaryKey(const ReferenceTarget& target) {
    return ColumnId(
        columnIdValue(target.table.value, std::string(kColumnInternalId)));
}

/// Shared reference/role planning: internal references get one FK column
/// per concrete target table (polymorphic targets: "<name>_<targettable>"),
/// external references get one varchar column.
std::vector<PropertyMappingId> planReferenceInto(
    PlannerState& state, TableMapping& table,
    const PropertyInfo& property, const ReferenceInfo& reference,
    std::optional<RoleStrongness> strongness, bool oppositeOrdered,
    bool nullable) {
    std::vector<PropertyMappingId> result;
    PropertyPath basePath;
    PropertyPathSegment baseSegment;
    baseSegment.kind = PathSegmentKind::Property;
    baseSegment.property = property.id;
    basePath.segments.push_back(baseSegment);
    const std::string baseName =
        state.policy.preferredColumnName(basePath);

    const auto targets =
        resolveReferenceTargets(state, reference.targetClasses);

    (void)property;

    const auto appendMapping = [&](const ColumnId& column,
                                   const std::vector<ReferenceTarget>& mappingTargets,
                                   ReferenceStorage storage,
                                   const std::string& idSuffix) {
        ReferenceMapping mapping;
        mapping.id = PropertyMappingId(propertyMappingIdValue(
            property.qualifiedName, table.id.value) + idSuffix);
        mapping.property = property.id;
        mapping.sourceTable = table.id;
        mapping.valueColumn = column;
        mapping.storage = storage;
        mapping.targets = mappingTargets;
        mapping.external = reference.external;
        if (strongness.has_value()) {
            mapping.strongness = *strongness;
        }
        // Ordered roles carry a sequence column "<role>_T_Seq" when the
        // opposite role is ordered (Java rule).
        if (oppositeOrdered) {
            const std::string orderName =
                baseName + "_" + std::string(kColumnSequence);
            ColumnMapping orderColumn;
            orderColumn.sqlName = state.registry.allocateColumn(
                table.id, orderName, property.qualifiedName + ".order");
            orderColumn.id = ColumnId(
                columnIdValue(table.id.value, orderColumn.sqlName));
            orderColumn.logicalKind = LogicalColumnKind::Int64;
            orderColumn.source =
                SystemColumnSource{SystemColumnKind::ReferenceOrder};
            orderColumn.nullable = nullable;
            mapping.orderColumn = orderColumn.id;
            table.columns.push_back(std::move(orderColumn));
        }
        result.push_back(mapping.id);
        state.propertyMappings.push_back(std::move(mapping));
    };

    if (reference.external || targets.empty()) {
        const ColumnId column = addExternalColumn(
            state, table, baseName, property.qualifiedName, nullable);
        appendMapping(column, {}, ReferenceStorage::ExternalIliTid, "");
        return result;
    }

    if (targets.size() == 1) {
        const ColumnId column = addForeignKeyColumn(
            state, table, baseName, property.qualifiedName,
            targets.front().table, targetPrimaryKey(targets.front()),
            nullable);
        appendMapping(column, targets, ReferenceStorage::InternalSqlId, "");
        return result;
    }

    // Polymorphic: one FK column per concrete target table, named
    // "<name>_<targettable>" (Java-compatible naming).
    for (const ReferenceTarget& target : targets) {
        const std::string targetTableSqlName = [&]() {
            for (const TableMapping& candidate : state.tables) {
                if (candidate.id == target.table) {
                    return candidate.sqlName;
                }
            }
            return target.table.value;
        }();
        const ColumnId column = addForeignKeyColumn(
            state, table, baseName + "_" + targetTableSqlName,
            property.qualifiedName + "+" + target.classId.value,
            target.table, targetPrimaryKey(target), true);
        appendMapping(column, {target}, ReferenceStorage::InternalSqlId,
                      "+" + target.classId.value);
    }
    return result;
}

} // namespace

void planReferenceProperty(PlannerState& state, TableMapping& table,
                           const model::ClassInfo& /*owner*/,
                           const model::PropertyInfo& property,
                           std::vector<PropertyMappingId>& out) {
    const auto& reference = std::get<ReferenceInfo>(property.type.value);
    // Reference attributes are always nullable (Java rule).
    const auto ids = planReferenceInto(state, table, property, reference,
                                       std::nullopt, false, true);
    for (const PropertyMappingId& id : ids) {
        out.push_back(id);
    }
}

void planRoleProperty(PlannerState& state, TableMapping& table,
                      const model::PropertyInfo& role,
                      bool oppositeOrdered, bool roleNotNull,
                      std::vector<PropertyMappingId>& out) {
    const auto& reference = std::get<ReferenceInfo>(role.type.value);
    // Association-table roles are NOT NULL; embedded roles follow their
    // cardinality (Java rules).
    const bool nullable =
        roleNotNull ? false : role.multiplicity.min == 0;
    const auto ids = planReferenceInto(state, table, role, reference,
                                       reference.strongness,
                                       oppositeOrdered, nullable);
    for (const PropertyMappingId& id : ids) {
        out.push_back(id);
    }
}

} // namespace mapping
} // namespace ili2db
