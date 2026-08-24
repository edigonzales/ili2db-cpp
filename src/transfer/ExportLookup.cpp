#include "ili2db/transfer/ExportLookup.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/Column.h"
#include "ili2db/transfer/ImportTypes.h"

#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace transfer {

namespace {

using mapping::ColumnMapping;
using mapping::SystemColumnKind;
using mapping::TableMapping;

[[noreturn]] void exportError(const std::string& message) {
    throw Ili2dbError(ErrorCode::TransferError, message);
}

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

ExportRow readOne(const schema::SqlDialect& dialect,
                  const TableMapping& table, db::RowCursor& cursor,
                  bool withSqlId) {
    ExportRow row;
    std::size_t position = 0;
    if (withSqlId) {
        const db::DbValue idValue = cursor.value(position);
        if (const auto* id = std::get_if<std::int64_t>(&idValue)) {
            row.sqlId = *id;
        } else if (const auto* id = std::get_if<std::int32_t>(&idValue)) {
            row.sqlId = *id;
        }
        ++position;
    }
    for (const ColumnMapping& column : table.columns) {
        if (column.source.index() == 0) {
            const auto& system =
                std::get<mapping::SystemColumnSource>(column.source);
            if (system.kind == SystemColumnKind::BasketId ||
                (withSqlId &&
                 system.kind == SystemColumnKind::InternalId)) {
                continue;
            }
        }
        db::DbValue value = cursor.isNull(position)
                                ? db::DbValue{db::Null{}}
                                : cursor.value(position);
        row.values.emplace_back(column.id, std::move(value));
        ++position;
    }
    (void)dialect;
    return row;
}

} // namespace

ExportLookup::ExportLookup(db::Connection& connection,
                           const mapping::MappingCatalog& catalog,
                           const schema::SqlDialect& dialect)
    : connection_(connection), catalog_(catalog), dialect_(dialect) {}

TransferIdentity ExportLookup::targetIdentity(
    std::int64_t sqlId, const mapping::ReferenceMapping& reference) {
    if (reference.targets.empty()) {
        exportError("reference mapping without targets");
    }
    const mapping::ReferenceTarget& target = reference.targets.front();
    const TableMapping& table = catalog_.table(target.table);
    const auto internalId = table.systemColumn(SystemColumnKind::InternalId);
    const auto iliTid = table.systemColumn(SystemColumnKind::IliTid);
    if (!internalId.has_value() || !iliTid.has_value()) {
        exportError("reference target table without T_Id/T_Ili_Tid: " +
                    table.sqlName);
    }
    const std::string tIdName =
        dialect_.quoteIdentifier(table.column(*internalId).sqlName);
    const std::string tidName =
        dialect_.quoteIdentifier(table.column(*iliTid).sqlName);

    std::string sql = "SELECT " + tidName + " FROM " +
                      dialect_.quoteIdentifier(table.sqlName) + " WHERE " +
                      tIdName + " = " + dialect_.placeholder(1);
    auto cursor = connection_.query(sql, {db::DbValue{sqlId}});
    if (!cursor->next()) {
        ErrorContext context;
        context.table = table.sqlName;
        throw Ili2dbError(ErrorCode::ReferenceResolutionError,
                          "referenced object with SQL id " +
                              std::to_string(sqlId) + " does not exist",
                          std::move(context));
    }
    TransferIdentity identity;
    if (cursor->isNull(0)) {
        exportError("referenced object has no TID (sql id " +
                    std::to_string(sqlId) + ", table " + table.sqlName +
                    ")");
    }
    const db::DbValue value = cursor->value(0);
    if (const auto* text = std::get_if<std::string>(&value)) {
        identity.iliTid = *text;
    } else if (const auto* uuid = std::get_if<db::Uuid>(&value)) {
        identity.iliTid = uuid->text;
    } else {
        exportError("referenced TID is neither text nor uuid");
    }
    identity.classId = target.classId;
    return identity;
}

std::vector<ExportRow> ExportLookup::structureRows(
    std::int64_t parentSqlId, const mapping::StructureMapping& structure) {
    const TableMapping& table = catalog_.table(structure.table);
    const std::string alias = "s";
    std::vector<std::string> expressions;
    for (const ColumnMapping& column : table.columns) {
        if (column.source.index() == 0) {
            const auto& system =
                std::get<mapping::SystemColumnSource>(column.source);
            if (system.kind == SystemColumnKind::BasketId) {
                continue;
            }
        }
        expressions.push_back(
            columnExpression(dialect_, table, column, alias));
    }
    std::string sql = "SELECT ";
    for (std::size_t index = 0; index < expressions.size(); ++index) {
        if (index > 0) {
            sql += ", ";
        }
        sql += expressions[index];
    }
    sql += " FROM " + dialect_.quoteIdentifier(table.sqlName) + " " + alias +
           " WHERE " + alias + "." +
           dialect_.quoteIdentifier(
               table.column(structure.parent.parentIdColumn).sqlName) +
           " = " + dialect_.placeholder(1) + " ORDER BY " + alias + "." +
           dialect_.quoteIdentifier("t_id");

    std::vector<ExportRow> rows;
    auto cursor = connection_.query(sql, {db::DbValue{parentSqlId}});
    while (cursor->next()) {
        rows.push_back(
            readOne(dialect_, table, *cursor, /*withSqlId=*/true));
    }
    return rows;
}

std::vector<ExportRow> ExportLookup::collectionRows(
    std::int64_t parentSqlId,
    const mapping::CollectionMapping& collection) {
    const TableMapping& table = catalog_.table(collection.table);
    const std::string alias = "c";
    std::string sql = "SELECT ";
    bool first = true;
    for (const ColumnMapping& column : table.columns) {
        if (column.source.index() == 0) {
            const auto& system =
                std::get<mapping::SystemColumnSource>(column.source);
            if (system.kind == SystemColumnKind::BasketId) {
                continue;
            }
        }
        if (!first) {
            sql += ", ";
        }
        first = false;
        sql += columnExpression(dialect_, table, column, alias);
    }
    sql += " FROM " + dialect_.quoteIdentifier(table.sqlName) + " " + alias +
           " WHERE " + alias + "." +
           dialect_.quoteIdentifier(
               table.column(collection.parentIdColumn).sqlName) +
           " = " + dialect_.placeholder(1) + " ORDER BY " + alias + "." +
           dialect_.quoteIdentifier("t_id");

    std::vector<ExportRow> rows;
    auto cursor = connection_.query(sql, {db::DbValue{parentSqlId}});
    while (cursor->next()) {
        rows.push_back(
            readOne(dialect_, table, *cursor, /*withSqlId=*/true));
    }
    return rows;
}

std::vector<ExportRow> ExportLookup::embeddedAssociationRows(
    std::int64_t containerSqlId,
    const mapping::ClassMapping& association,
    mapping::ColumnId embeddedRoleColumn) {
    const TableMapping& table = catalog_.table(association.mainTable);
    const std::string alias = "a";
    std::string sql = "SELECT ";
    bool first = true;
    for (const ColumnMapping& column : table.columns) {
        if (column.source.index() == 0) {
            const auto& system =
                std::get<mapping::SystemColumnSource>(column.source);
            if (system.kind == SystemColumnKind::BasketId) {
                continue;
            }
        }
        if (!first) {
            sql += ", ";
        }
        first = false;
        sql += columnExpression(dialect_, table, column, alias);
    }
    sql += " FROM " + dialect_.quoteIdentifier(table.sqlName) + " " + alias +
           " WHERE " + alias + "." +
           dialect_.quoteIdentifier(
               table.column(embeddedRoleColumn).sqlName) +
           " = " + dialect_.placeholder(1) + " ORDER BY " + alias + "." +
           dialect_.quoteIdentifier("t_id");

    std::vector<ExportRow> rows;
    auto cursor = connection_.query(sql, {db::DbValue{containerSqlId}});
    while (cursor->next()) {
        rows.push_back(
            readOne(dialect_, table, *cursor, /*withSqlId=*/true));
    }
    return rows;
}

} // namespace transfer
} // namespace ili2db
