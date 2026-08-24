#include "ili2db/mapping/MappingValidator.h"

#include "ili2db/core/Error.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <variant>

namespace ili2db {
namespace mapping {

namespace {

[[noreturn]] void fail(const std::string& message,
                       const std::string& table = {},
                       const std::string& column = {}) {
    ErrorContext context;
    context.table = table.empty() ? std::nullopt
                                  : std::optional<std::string>(table);
    context.column = column.empty() ? std::nullopt
                                    : std::optional<std::string>(column);
    throw Ili2dbError(ErrorCode::MappingInvariantViolation, message,
                      std::move(context));
}

std::string folded(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    });
    return value;
}

} // namespace

void MappingValidator::validate(const RelationalModel& model) const {
    // 1. Every TableId is unique.
    // 2. Every table sqlName is unique (case-insensitive).
    std::set<std::string> tableIds;
    std::set<std::string> tableNames;
    for (const TableMapping& table : model.tables()) {
        if (!tableIds.insert(table.id.value).second) {
            fail("duplicate table id '" + table.id.value + "'",
                 table.sqlName);
        }
        if (table.sqlName.empty()) {
            fail("table '" + table.id.value + "' has no sql name");
        }
        if (!tableNames.insert(folded(table.sqlName)).second) {
            fail("duplicate table name '" + table.sqlName + "'",
                 table.sqlName);
        }

        // 3. Column ids and names are unique within their table.
        std::set<std::string> columnIds;
        std::set<std::string> columnNames;
        bool hasPrimaryKey = false;
        for (const ColumnMapping& column : table.columns) {
            if (!columnIds.insert(column.id.value).second) {
                fail("duplicate column id '" + column.id.value +
                         "' in table '" + table.sqlName + "'",
                     table.sqlName);
            }
            if (column.sqlName.empty()) {
                fail("column '" + column.id.value + "' in table '" +
                         table.sqlName + "' has no sql name",
                     table.sqlName);
            }
            if (!columnNames.insert(folded(column.sqlName)).second) {
                fail("duplicate column name '" + column.sqlName +
                         "' in table '" + table.sqlName + "'",
                     table.sqlName, column.sqlName);
            }
            hasPrimaryKey = hasPrimaryKey || column.primaryKey;
        }
        // Every object-like data table carries t_id as primary key.
        if (table.kind != TableKind::Metadata && !hasPrimaryKey) {
            fail("table '" + table.sqlName + "' has no primary key",
                 table.sqlName);
        }
    }

    // 6. Every FK references existing tables and columns; the column counts
    //    match.
    for (const TableMapping& table : model.tables()) {
        for (const ForeignKeyMapping& foreignKey : table.foreignKeys) {
            if (foreignKey.sourceTable != table.id) {
                fail("foreign key '" + foreignKey.stableName +
                         "' is attached to the wrong table",
                     table.sqlName);
            }
            const TableMapping* target = nullptr;
            for (const TableMapping& candidate : model.tables()) {
                if (candidate.id == foreignKey.targetTable) {
                    target = &candidate;
                }
            }
            if (target == nullptr) {
                fail("foreign key '" + foreignKey.stableName +
                         "' references unknown table '" +
                         foreignKey.targetTable.value + "'",
                     table.sqlName);
                continue;
            }
            if (foreignKey.sourceColumns.size() !=
                foreignKey.targetColumns.size()) {
                fail("foreign key '" + foreignKey.stableName +
                         "' has mismatching column counts",
                     table.sqlName);
                continue;
            }
            for (const ColumnId& sourceColumn :
                 foreignKey.sourceColumns) {
                bool found = false;
                for (const ColumnMapping& column : table.columns) {
                    found = found || column.id == sourceColumn;
                }
                if (!found) {
                    fail("foreign key '" + foreignKey.stableName +
                             "' references unknown source column '" +
                             sourceColumn.value + "'",
                         table.sqlName);
                }
            }
            for (const ColumnId& targetColumn :
                 foreignKey.targetColumns) {
                bool found = false;
                for (const ColumnMapping& column : target->columns) {
                    found = found || column.id == targetColumn;
                }
                if (!found) {
                    fail("foreign key '" + foreignKey.stableName +
                             "' references unknown target column '" +
                             targetColumn.value + "'",
                         target->sqlName);
                }
            }
        }
    }

    // 4. Property mapping ids are unique; referenced tables/columns exist.
    std::set<std::string> propertyMappingIds;
    for (const PropertyMapping& mapping : model.properties()) {
        const PropertyMappingId id = std::visit(
            [](const auto& entry) { return entry.id; }, mapping);
        if (!propertyMappingIds.insert(id.value).second) {
            fail("duplicate property mapping id '" + id.value + "'");
        }
        if (id.value.empty()) {
            fail("property mapping with empty id");
        }

        // Resolve the referenced table (if the variant carries one).
        const TableId* tableId = nullptr;
        if (const auto* scalar = std::get_if<ScalarMapping>(&mapping)) {
            tableId = &scalar->table;
            const TableMapping& table = model.table(*tableId);
            bool found = false;
            for (const ColumnMapping& column : table.columns) {
                found = found || column.id == scalar->column;
            }
            if (!found) {
                fail("scalar mapping '" + scalar->id.value +
                         "' references unknown column '" +
                         scalar->column.value + "'",
                     table.sqlName);
            }
            if (scalar->scalarKind == model::ScalarKind::Unknown) {
                fail("scalar mapping '" + scalar->id.value +
                         "' has unresolved scalar kind",
                     table.sqlName);
            }
        } else if (const auto* collection =
                       std::get_if<CollectionMapping>(&mapping)) {
            tableId = &collection->table;
            const TableMapping& table = model.table(*tableId);
            // 10. Every LIST collection carries a sequence mapping; BAG may
            // carry one for deterministic export but it must never be
            // interpreted as fachliche order.
            if (collection->ordered &&
                !collection->sequenceColumn.has_value()) {
                fail("ordered collection mapping '" + collection->id.value +
                         "' has no sequence column");
            }
            for (const ColumnId* column :
                 {&collection->rowIdColumn, &collection->parentIdColumn,
                  &collection->valueColumn}) {
                bool found = false;
                for (const ColumnMapping& candidate : table.columns) {
                    found = found || candidate.id == *column;
                }
                if (!found) {
                    fail("collection mapping '" + collection->id.value +
                             "' references unknown column '" + column->value +
                             "'",
                         table.sqlName);
                }
            }
        } else if (const auto* structure =
                       std::get_if<StructureMapping>(&mapping)) {
            tableId = &structure->table;
            model.table(*tableId);
            // 11. Every structure row has a parent link.
            if (structure->parent.parentTable.value.empty() ||
                structure->parent.parentIdColumn.value.empty()) {
                fail("structure mapping '" + structure->id.value +
                         "' has no parent link");
            }
            model.table(structure->parent.parentTable);
        } else if (const auto* reference =
                       std::get_if<ReferenceMapping>(&mapping)) {
            tableId = &reference->sourceTable;
            const TableMapping& source = model.table(*tableId);
            // 12. Every internal reference has a resolvable target set;
            // the value column must exist in the source table.
            bool columnFound = false;
            for (const ColumnMapping& column : source.columns) {
                columnFound = columnFound || column.id == reference->valueColumn;
            }
            if (!columnFound) {
                fail("reference mapping '" + reference->id.value +
                         "' references unknown column '" +
                         reference->valueColumn.value + "'",
                     source.sqlName);
            }
            if (reference->storage == ReferenceStorage::InternalSqlId &&
                reference->targets.empty()) {
                fail("internal reference mapping '" + reference->id.value +
                         "' has no targets");
            }
            for (const ReferenceTarget& target : reference->targets) {
                model.table(target.table);
            }
            if (reference->orderColumn.has_value()) {
                bool orderFound = false;
                for (const ColumnMapping& column : source.columns) {
                    orderFound =
                        orderFound || column.id == *reference->orderColumn;
                }
                if (!orderFound) {
                    fail("reference mapping '" + reference->id.value +
                             "' has an unknown order column",
                         source.sqlName);
                }
            }
        } else if (const auto* geometry =
                       std::get_if<GeometryMapping>(&mapping)) {
            tableId = &geometry->table;
            model.table(*tableId);
            // 13. Every geometry has a dimension and a CRS decision.
            if (geometry->dimension != 2 && geometry->dimension != 3) {
                fail("geometry mapping '" + geometry->id.value +
                         "' has invalid dimension " +
                         std::to_string(geometry->dimension));
            }
            if (geometry->crs.authority.empty() ||
                geometry->crs.code <= 0) {
                fail("geometry mapping '" + geometry->id.value +
                         "' has no CRS decision");
            }
        }
        (void)tableId;
    }

    // 7./8. Inheritance chains: acyclic, unique tables, consistent with the
    // declared strategy.
    for (const ClassMapping& klass : model.classes()) {
        std::set<std::string> chainTables;
        for (const TableId& table : klass.inheritance.tableChain) {
            if (!chainTables.insert(table.value).second) {
                fail("class '" + klass.classId.value +
                         "' has a table chain containing '" + table.value +
                         "' twice");
            }
        }
        if (klass.inheritance.tableChain.empty()) {
            if (klass.topLevelTransferable) {
                fail("class '" + klass.classId.value +
                         "' has an empty table chain");
            }
            continue;  // abstract class: storage lives in descendant tables
        }
        if (klass.inheritance.tableChain.front() != klass.mainTable) {
            fail("class '" + klass.classId.value +
                     "' main table is not the chain root");
        }
        if (!klass.inheritance.baseClass.has_value() &&
            klass.inheritance.tableChain.size() != 1) {
            fail("class '" + klass.classId.value +
                     "' has no base class but a multi-table chain");
        }
        if (klass.inheritance.classId != klass.classId) {
            fail("class '" + klass.classId.value +
                     "' has a mismatching inheritance class id");
        }

        // 4b. Every property reference of the class mapping exists.
        for (const PropertyMappingId& property : klass.properties) {
            bool found = false;
            for (const PropertyMapping& mapping : model.properties()) {
                const PropertyMappingId id =
                    std::visit([](const auto& entry) { return entry.id; },
                               mapping);
                found = found || id == property;
            }
            if (!found) {
                fail("class '" + klass.classId.value +
                         "' references unknown property mapping '" +
                         property.value + "'");
            }
        }
    }

    // Class mapping ids are unique; main tables must exist for top-level
    // transferable classes. Abstract classes (Subclass strategy) have no own
    // table: their mainTable id is empty and their chain is empty.
    std::set<std::string> classIds;
    for (const ClassMapping& klass : model.classes()) {
        if (!classIds.insert(klass.classId.value).second) {
            fail("duplicate class mapping for '" + klass.classId.value +
                 "'");
        }
        if (!klass.mainTable.value.empty()) {
            model.table(klass.mainTable);
        } else if (klass.topLevelTransferable) {
            fail("transferable class '" + klass.classId.value +
                     "' has no main table");
        }
    }

    // 14. All mapping ids are non-empty, stable strings.
    for (const TableMapping& table : model.tables()) {
        if (table.id.value.empty()) {
            fail("table with empty id", table.sqlName);
        }
    }
}

} // namespace mapping
} // namespace ili2db
