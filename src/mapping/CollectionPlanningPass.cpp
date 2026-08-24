#include "PassHelpers.h"
#include "PlannerState.h"

#include "ili2db/model/ModelView.h"

#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace mapping {

void planScalarColumn(PlannerState& state, TableMapping& table,
                      const model::ClassInfo& owner,
                      const model::PropertyInfo& property,
                      std::vector<PropertyMappingId>& out);

namespace {

using model::ClassInfo;
using model::PropertyInfo;
using model::ScalarTypeInfo;

} // namespace

void planCollectionProperty(PlannerState& state, TableMapping& parentTable,
                            const model::ClassInfo& owner,
                            const model::PropertyInfo& property,
                            const model::CollectionTypeInfo& collection,
                            std::vector<PropertyMappingId>& out) {
    if (collection.elementType == nullptr) {
        throwUnsupported(owner, &property, "a collection without element type",
                         "invalid model");
    }

    const std::string tableKey =
        parentTable.id.value + "." + property.name;
    TableMapping table;
    table.id = TableId(tableKey);
    table.kind = TableKind::PrimitiveCollection;
    table.sqlName = state.registry.allocateTable(
        {state.policy.preferredSecondaryTableName(
            owner, property, TableKind::PrimitiveCollection)},
        tableKey);

    addSystemColumns(state, table);
    addSequenceColumn(state, table);

    // Parent link: "<parentTable>_<attr>", not null (collection rows always
    // belong to an owner).
    PropertyPath attributePath;
    PropertyPathSegment segment;
    segment.kind = PathSegmentKind::Property;
    segment.property = property.id;
    attributePath.segments.push_back(segment);
    // Parent column uses the raw lowercased attribute name (no reserved
    // word prefix; Java mapIliAttributeDefReverse behavior).
    std::string rawName = property.name;
    std::transform(rawName.begin(), rawName.end(), rawName.begin(),
                   [](char c) {
                       return static_cast<char>(
                           std::tolower(static_cast<unsigned char>(c)));
                   });
    const std::string parentPreferred =
        parentColumnPreferredName(parentTable.sqlName, rawName);
    ColumnMapping parentColumn;
    parentColumn.sqlName = state.registry.allocateColumn(
        table.id, parentPreferred, property.qualifiedName);
    parentColumn.id = ColumnId(columnIdValue(table.id.value, parentColumn.sqlName));
    parentColumn.logicalKind = LogicalColumnKind::Int64;
    parentColumn.source = SystemColumnSource{SystemColumnKind::ParentId};
    parentColumn.nullable = false;
    const ColumnId parentColumnId = parentColumn.id;
    table.columns.push_back(std::move(parentColumn));

    if (state.options.createForeignKeys) {
        ForeignKeyMapping foreignKey;
        foreignKey.stableName =
            table.sqlName + "_" + parentColumnId.value;
        foreignKey.sourceTable = table.id;
        foreignKey.sourceColumns.push_back(parentColumnId);
        foreignKey.targetTable = parentTable.id;
        foreignKey.targetColumns.push_back(ColumnId(columnIdValue(
            parentTable.id.value, std::string(kColumnInternalId))));
        table.foreignKeys.push_back(std::move(foreignKey));
        if (state.options.createForeignKeyIndexes) {
            IndexMapping index;
            index.stableName =
                table.sqlName + "_" + parentColumnId.value + "_idx";
            index.table = table.id;
            index.columns.push_back(parentColumnId);
            table.indexes.push_back(std::move(index));
        }
    }

    const TableId tableId = table.id;
    const ColumnId rowIdColumn = ColumnId(
        columnIdValue(tableId.value, std::string(kColumnInternalId)));
    state.tables.push_back(std::move(table));

    // Value column: named after the collection attribute.
    TableMapping* collectionTable = nullptr;
    for (TableMapping& candidate : state.tables) {
        if (candidate.id == tableId) {
            collectionTable = &candidate;
        }
    }

    const auto& element = *collection.elementType;
    const std::string valueColumnName = [&]() {
        PropertyPath valuePath;
        PropertyPathSegment valueSegment;
        valueSegment.kind = PathSegmentKind::Property;
        valueSegment.property = property.id;
        valuePath.segments.push_back(valueSegment);
        const std::string preferred =
            state.policy.preferredColumnName(valuePath);
        return preferred.empty() ? property.name : preferred;
    }();
    PropertyPath valuePath;
    PropertyPathSegment valueSegment;
    valueSegment.kind = PathSegmentKind::Property;
    valueSegment.property = property.id;
    valuePath.segments.push_back(valueSegment);

    if (const auto* scalar = std::get_if<ScalarTypeInfo>(&element.value)) {
        // The value column is part of the CollectionMapping; no separate
        // scalar mapping is registered.
        ColumnMapping column;
        column.sqlName = state.registry.allocateColumn(
            tableId, valueColumnName, property.qualifiedName);
        column.id = ColumnId(columnIdValue(tableId.value, column.sqlName));
        column.logicalKind = logicalColumnKindOf(*scalar);
        column.source = PropertyColumnSource{valuePath};
        column.nullable = property.multiplicity.min == 0;
        if (scalar->kind == model::ScalarKind::Text && scalar->maxLength) {
            column.maxLength = scalar->maxLength;
        }
        if (scalar->kind == model::ScalarKind::Decimal &&
            scalar->precision.has_value() && scalar->scale.has_value()) {
            column.decimal = DecimalSpec{*scalar->precision, *scalar->scale};
        }
        collectionTable->columns.push_back(std::move(column));
    } else if (std::get_if<model::ReferenceInfo>(&element.value) != nullptr) {
        // 2.4 LIST/BAG OF REFERENCE TO: the value column stores the
        // internal SQL id (bigint + FK) when the target resolves to a
        // single concrete table (Java behavior); otherwise the referenced
        // TID lexically.
        const auto targets = resolveReferenceTargets(
            state, std::get<model::ReferenceInfo>(element.value)
                       .targetClasses);
        ColumnMapping column;
        column.sqlName = state.registry.allocateColumn(
            tableId, valueColumnName, property.qualifiedName);
        column.id = ColumnId(columnIdValue(tableId.value, column.sqlName));
        column.source = PropertyColumnSource{valuePath};
        column.nullable = property.multiplicity.min == 0;
        if (targets.size() == 1) {
            column.logicalKind = LogicalColumnKind::Int64;
            collectionTable->columns.push_back(std::move(column));
            if (state.options.createForeignKeys) {
                ForeignKeyMapping foreignKey;
                foreignKey.stableName =
                    collectionTable->sqlName + "_" + valueColumnName;
                foreignKey.sourceTable = tableId;
                foreignKey.sourceColumns.push_back(
                    ColumnId(columnIdValue(tableId.value, valueColumnName)));
                foreignKey.targetTable = targets.front().table;
                foreignKey.targetColumns.push_back(
                    ColumnId(columnIdValue(targets.front().table.value,
                                           std::string(kColumnInternalId))));
                collectionTable->foreignKeys.push_back(
                    std::move(foreignKey));
            }
        } else {
            column.logicalKind = LogicalColumnKind::String;
            column.maxLength = 255;
            collectionTable->columns.push_back(std::move(column));
        }
    } else {
        throwUnsupported(owner, &property,
                         "a collection with an unsupported element type",
                         "not supported by the profile");
    }

    CollectionMapping mapping;
    mapping.id = PropertyMappingId(
        propertyMappingIdValue(property.qualifiedName, tableId.value));
    mapping.property = property.id;
    mapping.table = tableId;
    mapping.rowIdColumn = rowIdColumn;
    mapping.parentIdColumn = parentColumnId;
    mapping.valueColumn =
        ColumnId(columnIdValue(tableId.value, valueColumnName));
    mapping.sequenceColumn =
        collectionTable->systemColumn(SystemColumnKind::Sequence);
    mapping.ordered = collection.ordered;
    mapping.referenceValues =
        std::get_if<model::ReferenceInfo>(&element.value) != nullptr;
    if (mapping.referenceValues) {
        mapping.externalReferenceValues =
            std::get<model::ReferenceInfo>(element.value).external;
    }
    out.push_back(mapping.id);
    state.propertyMappings.push_back(std::move(mapping));
}

} // namespace mapping
} // namespace ili2db
