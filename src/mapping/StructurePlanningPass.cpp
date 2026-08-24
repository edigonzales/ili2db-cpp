#include "PassHelpers.h"
#include "PlannerState.h"

#include "ili2db/core/Error.h"
#include "ili2db/model/ModelView.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace mapping {

void planCollectionProperty(PlannerState& state, TableMapping& parentTable,
                            const model::ClassInfo& owner,
                            const model::PropertyInfo& property,
                            const model::CollectionTypeInfo& collection,
                            std::vector<PropertyMappingId>& out);

void planReferenceProperty(PlannerState& state, TableMapping& table,
                           const model::ClassInfo& owner,
                           const model::PropertyInfo& property,
                           std::vector<PropertyMappingId>& out);

void planStructurePropertyInternal(PlannerState& state,
                                   TableMapping& parentTable,
                                   const model::ClassInfo& owner,
                                   const model::PropertyInfo& property,
                                   const model::CollectionTypeInfo& collection,
                                   std::vector<PropertyMappingId>& out);

namespace {

using model::ClassId;
using model::ClassInfo;
using model::PropertyInfo;
using model::ScalarTypeInfo;
using model::StructureTypeInfo;

/// Lowercased attribute part of a parent column name ("address");
/// deliberately without the reserved-word "a" prefix (Java
/// mapIliAttributeDefReverse uses the raw attribute name).
std::string attributeNameForColumn(const PlannerState& state,
                                   const PropertyInfo& property) {
    (void)state;
    std::string name = property.name;
    std::transform(name.begin(), name.end(), name.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    });
    return name;
}

/// Declared attributes of the structure class chain, own attributes first
/// (Java table layout) then attributes of abstract structure bases (copied,
/// root to leaf). Concrete structure ancestors keep their columns in their
/// own tables.
std::vector<PropertyInfo> structureStorageProperties(
    const PlannerState& state, const ClassId& structureClass) {
    std::vector<PropertyInfo> own;
    std::vector<PropertyInfo> inherited;
    for (const ClassId& level :
         state.view.inheritanceChain(structureClass)) {
        const ClassInfo levelInfo = state.view.classInfo(level);
        if (levelInfo.kind != model::ClassKind::Structure) {
            continue;
        }
        if (level == structureClass || levelInfo.abstract) {
            for (const model::PropertyId& propertyId :
                 state.view.declaredProperties(level)) {
                const PropertyInfo property =
                    state.view.propertyInfo(propertyId);
                if (property.kind != model::PropertyKind::Attribute ||
                    property.transient) {
                    continue;
                }
                if (level == structureClass) {
                    own.push_back(property);
                } else {
                    inherited.push_back(property);
                }
            }
        }
    }
    own.insert(own.end(), inherited.begin(), inherited.end());
    return own;
}

/// One table per concrete structure class (Java layout): the first use
/// creates the table with its system columns and member columns; further
/// (owner, attribute) pairs add their own parent column and mapping.
void planStructureTable(PlannerState& state, TableMapping& parentTable,
                        const ClassInfo& owner,
                        const PropertyInfo& property,
                        const ClassId& structureClass, bool ordered,
                        std::vector<PropertyMappingId>& out) {
    const ClassInfo structureInfo = state.view.classInfo(structureClass);

    // Polymorphic structure attributes (abstract structure type) would need
    // one table per concrete subtype plus a discriminator; fail closed.
    if (structureInfo.abstract && !structureInfo.directSubclasses.empty()) {
        throwUnsupported(owner, &property,
                         "an attribute typed by an abstract structure "
                         "(polymorphic structures)",
                         "planned for a later phase");
    }

    // Recursion guard: a structure containing (transitively) itself would
    // expand infinitely (the pinned ilic compiler crashes on such models
    // before reaching the planner; kept as defense in depth).
    if (!state.activeStructureTables.insert(structureClass.value).second) {
        throwUnsupported(owner, &property, "a recursive structure attribute",
                         "not supported by the profile");
    }

    const TableId parentTableId = parentTable.id;
    const std::string parentTableSqlName = parentTable.sqlName;

    // Find or create the shared structure table.
    TableId tableId = TableId(structureClass.value);
    bool tableExists = false;
    for (const TableMapping& candidate : state.tables) {
        if (candidate.id == tableId) {
            tableExists = true;
            break;
        }
    }
    if (!tableExists) {
        TableMapping table;
        table.id = tableId;
        table.kind = TableKind::Structure;
        table.mappedClass = structureClass;
        table.sqlName = state.registry.allocateTable(
            state.policy.tableNameCandidates(structureInfo),
            structureClass.value);
        addSystemColumns(state, table);
        addSequenceColumn(state, table);
        state.tables.push_back(std::move(table));
    }

    TableMapping* structureTable = nullptr;
    const auto locateStructureTable = [&]() {
        structureTable = nullptr;
        for (TableMapping& candidate : state.tables) {
            if (candidate.id == tableId) {
                structureTable = &candidate;
            }
        }
        if (structureTable == nullptr) {
            throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                              "missing structure table '" + tableId.value +
                                  "'");
        }
    };

    // The structure's own columns are planned once, when the table is
    // created (further owners only add their parent link).
    if (!tableExists) {
        for (const PropertyInfo& member :
             structureStorageProperties(state, structureClass)) {
            // Re-locate the structure table: nested planning appends tables.
            locateStructureTable();
            if (std::get_if<ScalarTypeInfo>(&member.type.value) != nullptr) {
                planScalarColumn(state, *structureTable, structureInfo,
                                 member, out);
            } else if (const auto* collection =
                           std::get_if<model::CollectionTypeInfo>(
                               &member.type.value)) {
                if (collection->elementType != nullptr &&
                    std::get_if<StructureTypeInfo>(
                        &collection->elementType->value) != nullptr) {
                    planStructurePropertyInternal(
                        state, *structureTable, structureInfo, member,
                        *collection, out);
                } else {
                    planCollectionProperty(state, *structureTable,
                                           structureInfo, member,
                                           *collection, out);
                }
            } else if (std::get_if<model::ReferenceInfo>(
                           &member.type.value) != nullptr) {
                planReferenceProperty(state, *structureTable, structureInfo,
                                      member, out);
            } else if (std::get_if<model::GeometryInfo>(
                           &member.type.value) != nullptr) {
                planGeometryProperty(state, *structureTable, structureInfo,
                                     member, out);
            } else {
                throwUnsupported(structureInfo, &member,
                                 "an unsupported attribute type inside a "
                                 "structure",
                                 "not supported by the profile");
            }
        }
    }
    // Parent link: "<parentTable>_<attr>" referencing the owner table.
    locateStructureTable();
    const std::string parentPreferred = parentColumnPreferredName(
        parentTableSqlName, attributeNameForColumn(state, property));
    ColumnMapping parentColumn;
    parentColumn.sqlName = state.registry.allocateColumn(
        tableId, parentPreferred, property.qualifiedName);
    parentColumn.id = ColumnId(columnIdValue(tableId.value, parentColumn.sqlName));
    parentColumn.logicalKind = LogicalColumnKind::Int64;
    parentColumn.source = SystemColumnSource{SystemColumnKind::ParentId};
    parentColumn.nullable = true;
    const ColumnId parentColumnId = parentColumn.id;
    structureTable->columns.push_back(std::move(parentColumn));

    if (state.options.createForeignKeys) {
        ForeignKeyMapping foreignKey;
        foreignKey.stableName =
            structureTable->sqlName + "_" + parentColumnId.value;
        foreignKey.sourceTable = tableId;
        foreignKey.sourceColumns.push_back(parentColumnId);
        foreignKey.targetTable = parentTableId;
        foreignKey.targetColumns.push_back(ColumnId(columnIdValue(
            parentTableId.value, std::string(kColumnInternalId))));
        structureTable->foreignKeys.push_back(std::move(foreignKey));
        if (state.options.createForeignKeyIndexes) {
            IndexMapping index;
            index.stableName =
                structureTable->sqlName + "_" + parentColumnId.value + "_idx";
            index.table = tableId;
            index.columns.push_back(parentColumnId);
            structureTable->indexes.push_back(std::move(index));
        }
    }

    state.activeStructureTables.erase(structureClass.value);

    // StructureMapping for this (owner, attribute) pair.
    StructureMapping mapping;
    mapping.id = PropertyMappingId(
        propertyMappingIdValue(property.qualifiedName, tableId.value));
    mapping.property = property.id;
    mapping.structureClass = structureClass;
    mapping.table = tableId;
    mapping.parent.parentTable = parentTableId;
    mapping.parent.ownerProperty = property.id;
    mapping.parent.parentIdColumn = parentColumnId;
    // Re-locate to read the t_seq column id.
    for (const TableMapping& candidate : state.tables) {
        if (candidate.id == tableId) {
            mapping.parent.sequenceColumn =
                candidate.systemColumn(SystemColumnKind::Sequence);
        }
    }
    mapping.ordered = ordered;
    out.push_back(mapping.id);
    state.propertyMappings.push_back(std::move(mapping));
}

}  // namespace

void planStructurePropertyInternal(PlannerState& state,
                                   TableMapping& parentTable,
                                   const ClassInfo& owner,
                                   const PropertyInfo& property,
                                   const model::CollectionTypeInfo& collection,
                                   std::vector<PropertyMappingId>& out) {
    if (collection.elementType == nullptr) {
        throwUnsupported(owner, &property, "a collection without element type",
                         "invalid model");
    }
    const auto& structure =
        std::get<StructureTypeInfo>(collection.elementType->value);
    planStructureTable(state, parentTable, owner, property,
                       structure.structureClass, collection.ordered, out);
}

void planStructureProperty(PlannerState& state, TableMapping& parentTable,
                           const model::ClassInfo& owner,
                           const model::PropertyInfo& property,
                           const model::CollectionTypeInfo& collection,
                           std::vector<PropertyMappingId>& out) {
    planStructurePropertyInternal(state, parentTable, owner, property,
                                  collection, out);
}

} // namespace mapping
} // namespace ili2db
