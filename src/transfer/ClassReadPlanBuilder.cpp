#include "ili2db/transfer/ClassReadPlanBuilder.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/Column.h"

#include <string>
#include <vector>

namespace ili2db {
namespace transfer {

namespace {

using mapping::ColumnMapping;
using mapping::SystemColumnKind;
using mapping::TableMapping;

/// Column selection expression: plain column or the backend WKB accessor
/// for geometry (05 §5.6).
std::string columnExpression(const schema::SqlDialect& dialect,
                             const TableMapping& table,
                             const ColumnMapping& column,
                             const std::string& alias) {
    if (column.logicalKind == mapping::LogicalColumnKind::Geometry) {
        return "ST_AsEWKB(" + alias + "." +
               dialect.quoteIdentifier(column.sqlName) + ")";
    }
    return alias + "." + dialect.quoteIdentifier(column.sqlName);
}

} // namespace

ClassReadPlan ClassReadPlanBuilder::build(
    const mapping::ClassMapping& classMapping,
    const mapping::MappingCatalog& catalog,
    const schema::SqlDialect& dialect) const {
    ClassReadPlan plan;
    plan.classId = classMapping.classId;
    plan.tableChain = classMapping.inheritance.tableChain;

    if (plan.tableChain.empty()) {
        throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                          "class without table chain: " +
                              classMapping.classId.value);
    }

    std::string select;
    std::string from;
    std::string order;
    std::string where;
    for (std::size_t chainIndex = 0; chainIndex < plan.tableChain.size();
         ++chainIndex) {
        const TableMapping& table = catalog.table(plan.tableChain[chainIndex]);
        const std::string alias = "t" + std::to_string(chainIndex);
        if (from.empty()) {
            from = dialect.quoteIdentifier(table.sqlName) + " " + alias;
        } else {
            from += " JOIN " + dialect.quoteIdentifier(table.sqlName) + " " +
                    alias + " ON " + alias + "." +
                    dialect.quoteIdentifier("t_id") + " = t0." +
                    dialect.quoteIdentifier("t_id");
        }
        for (const ColumnMapping& column : table.columns) {
            if (column.source.index() == 0) {
                const auto& system =
                    std::get<mapping::SystemColumnSource>(column.source);
                if (system.kind == SystemColumnKind::BasketId) {
                    continue;  // basket is the filter, not a value
                }
            }
            if (!select.empty()) {
                select += ", ";
            }
            select += columnExpression(dialect, table, column, alias);
            plan.bindings.push_back(ResultColumnBinding{table.id, column.id});
        }
        if (chainIndex == 0) {
            where = alias + "." + dialect.quoteIdentifier("t_basket") +
                    " = " + dialect.placeholder(1);
            order = alias + "." + dialect.quoteIdentifier("t_id");
        }
    }

    plan.sql = "SELECT " + select + " FROM " + from + " WHERE " + where +
               " ORDER BY " + order;
    return plan;
}

} // namespace transfer
} // namespace ili2db
