#include "ili2db/postgres/PgSchemaInspector.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace postgres {

namespace {

using db::DbValue;
using db::IntrospectedColumn;
using db::IntrospectedSchema;
using db::IntrospectedTable;

std::string expectText(const db::RowCursor& cursor, std::size_t column,
                       const std::string& what) {
    if (cursor.isNull(column)) {
        throw Ili2dbError(ErrorCode::MetadataMissing,
                          "introspection: null " + what);
    }
    const db::DbValue value = cursor.value(column);
    const auto* text = std::get_if<std::string>(&value);
    if (text == nullptr) {
        throw Ili2dbError(ErrorCode::MetadataMissing,
                          "introspection: non-text " + what);
    }
    return *text;
}

std::string textOrNull(const db::RowCursor& cursor, std::size_t column) {
    if (cursor.isNull(column)) {
        return {};
    }
    const db::DbValue value = cursor.value(column);
    return std::get<std::string>(value);
}

std::int64_t expectInt(const db::RowCursor& cursor, std::size_t column,
                       const std::string& what) {
    if (cursor.isNull(column)) {
        throw Ili2dbError(ErrorCode::MetadataMissing,
                          "introspection: null " + what);
    }
    const db::DbValue value = cursor.value(column);
    if (const auto* result = std::get_if<std::int64_t>(&value)) {
        return *result;
    }
    if (const auto* result = std::get_if<std::int32_t>(&value)) {
        return *result;
    }
    throw Ili2dbError(ErrorCode::MetadataMissing,
                      "introspection: non-integer " + what);
}

} // namespace

db::IntrospectedSchema PgSchemaInspector::inspect(
    db::Connection& connection, std::string_view schema) const {
    IntrospectedSchema result;
    result.name = std::string(schema);

    std::map<std::string, IntrospectedTable> tables;
    const auto tableAt = [&tables](const std::string& name) -> IntrospectedTable& {
        auto entry = tables.find(name);
        if (entry == tables.end()) {
            entry = tables.emplace(name, IntrospectedTable{}).first;
            entry->second.name = name;
        }
        return entry->second;
    };

    // Columns via pg_catalog so geometry typmods are reported in full
    // ("geometry(Point,2056)") instead of information_schema's opaque
    // "USER-DEFINED".
    {
        auto cursor = connection.query(
            "SELECT c.relname, a.attname, format_type(a.atttypid, "
            "a.atttypmod), NOT a.attnotnull, "
            "pg_get_expr(d.adbin, d.adrelid, true) "
            "FROM pg_attribute a "
            "JOIN pg_class c ON c.oid = a.attrelid "
            "JOIN pg_namespace n ON n.oid = c.relnamespace "
            "LEFT JOIN pg_attrdef d ON d.adrelid = a.attrelid "
            "AND d.adnum = a.attnum "
            "WHERE n.nspname = $1 AND c.relkind IN ('r','p') "
            "AND a.attnum > 0 AND NOT a.attisdropped "
            "ORDER BY c.relname, a.attnum",
            {DbValue{std::string(schema)}});
        while (cursor->next()) {
            IntrospectedColumn column;
            const std::string tableName = expectText(*cursor, 0, "table");
            column.name = expectText(*cursor, 1, "column name");
            column.dataType = expectText(*cursor, 2, "column type");
            column.nullable = std::get<bool>(cursor->value(3));
            if (!cursor->isNull(4)) {
                column.defaultValue = expectText(*cursor, 4, "default value");
            }
            tableAt(tableName).columns.push_back(std::move(column));
        }
    }

    // Primary key membership.
    {
        auto cursor = connection.query(
            "SELECT tc.table_name, kcu.column_name "
            "FROM information_schema.table_constraints tc "
            "JOIN information_schema.key_column_usage kcu "
            "ON kcu.constraint_name = tc.constraint_name "
            "AND kcu.constraint_schema = tc.constraint_schema "
            "WHERE tc.constraint_type = 'PRIMARY KEY' "
            "AND tc.table_schema = $1 "
            "ORDER BY tc.table_name, kcu.ordinal_position",
            {DbValue{std::string(schema)}});
        while (cursor->next()) {
            const std::string tableName = expectText(*cursor, 0, "table");
            const std::string columnName =
                expectText(*cursor, 1, "pk column");
            for (IntrospectedColumn& column :
                 tableAt(tableName).columns) {
                if (column.name == columnName) {
                    column.primaryKey = true;
                }
            }
        }
    }

    // Foreign keys (pg_constraint with positional pairing of source and
    // referenced columns via generate_subscripts).
    {
        auto cursor = connection.query(
            "SELECT t.relname, con.conname, pa.attname, rt.relname, "
            "pra.attname "
            "FROM pg_constraint con "
            "JOIN pg_class t ON t.oid = con.conrelid "
            "JOIN pg_class rt ON rt.oid = con.confrelid "
            "JOIN pg_namespace n ON n.oid = t.relnamespace "
            "CROSS JOIN LATERAL generate_subscripts(con.conkey, 1) AS s "
            "JOIN pg_attribute pa ON pa.attrelid = con.conrelid "
            "AND pa.attnum = con.conkey[s] "
            "JOIN pg_attribute pra ON pra.attrelid = con.confrelid "
            "AND pra.attnum = con.confkey[s] "
            "WHERE n.nspname = $1 AND con.contype = 'f' "
            "ORDER BY t.relname, con.conname, s",
            {DbValue{std::string(schema)}});
        while (cursor->next()) {
            const std::string tableName = expectText(*cursor, 0, "table");
            const std::string name = expectText(*cursor, 1, "fk name");
            const std::string columnName = expectText(*cursor, 2, "fk col");
            const std::string referencedTable =
                expectText(*cursor, 3, "referenced table");
            const std::string referencedColumn =
                expectText(*cursor, 4, "referenced column");

            IntrospectedTable& table = tableAt(tableName);
            db::IntrospectedForeignKey* foreignKey = nullptr;
            for (db::IntrospectedForeignKey& candidate :
                 table.foreignKeys) {
                if (candidate.name == name) {
                    foreignKey = &candidate;
                    break;
                }
            }
            if (foreignKey == nullptr) {
                table.foreignKeys.push_back(db::IntrospectedForeignKey{});
                foreignKey = &table.foreignKeys.back();
                foreignKey->name = name;
                foreignKey->referencedTable = referencedTable;
            }
            foreignKey->columns.push_back(columnName);
            foreignKey->referencedColumns.push_back(referencedColumn);
        }
    }

    // Indexes (one row per index column; grouped here).
    {
        auto cursor = connection.query(
            "SELECT t.relname, i.relname, ix.indisunique, am.amname, "
            "pg_get_indexdef(ix.indexrelid, k + 1, true) "
            "FROM pg_index ix "
            "JOIN pg_class t ON t.oid = ix.indrelid "
            "JOIN pg_class i ON i.oid = ix.indexrelid "
            "JOIN pg_namespace n ON n.oid = t.relnamespace "
            "JOIN pg_am am ON am.oid = i.relam "
            "CROSS JOIN LATERAL generate_series(0, ix.indnkeyatts - 1) "
            "AS k "
            "WHERE n.nspname = $1 AND t.relkind IN ('r','p') "
            "ORDER BY t.relname, i.relname, k",
            {DbValue{std::string(schema)}});
        while (cursor->next()) {
            const std::string tableName = expectText(*cursor, 0, "table");
            const std::string indexName = expectText(*cursor, 1, "index");
            const bool unique = std::get<bool>(cursor->value(2));
            const std::string method = expectText(*cursor, 3, "method");
            const std::string column = expectText(*cursor, 4, "index col");

            IntrospectedTable& table = tableAt(tableName);
            db::IntrospectedIndex* index = nullptr;
            for (db::IntrospectedIndex& candidate : table.indexes) {
                if (candidate.name == indexName) {
                    index = &candidate;
                    break;
                }
            }
            if (index == nullptr) {
                table.indexes.push_back(db::IntrospectedIndex{});
                index = &table.indexes.back();
                index->name = indexName;
                index->unique = unique;
                index->method = method;
            }
            index->columns.push_back(column);
        }
    }

    // Unique/check constraints.
    {
        auto cursor = connection.query(
            "SELECT t.relname, con.conname, con.contype, "
            "pg_get_constraintdef(con.oid, true) "
            "FROM pg_constraint con "
            "JOIN pg_class t ON t.oid = con.conrelid "
            "JOIN pg_namespace n ON n.oid = t.relnamespace "
            "WHERE n.nspname = $1 AND con.contype IN ('u','c') "
            "AND t.relkind IN ('r','p') "
            "ORDER BY t.relname, con.conname",
            {DbValue{std::string(schema)}});
        while (cursor->next()) {
            const std::string tableName = expectText(*cursor, 0, "table");
            db::IntrospectedConstraint constraint;
            constraint.name = expectText(*cursor, 1, "constraint name");
            constraint.kind = textOrNull(*cursor, 2) == "u" ? "unique"
                                                            : "check";
            constraint.definition = expectText(*cursor, 3, "constraint def");
            tableAt(tableName).constraints.push_back(std::move(constraint));
        }
    }

    // Sequences (relkind 'S').
    {
        auto cursor = connection.query(
            "SELECT c.relname FROM pg_class c "
            "JOIN pg_namespace n ON n.oid = c.relnamespace "
            "WHERE n.nspname = $1 AND c.relkind = 'S' "
            "ORDER BY c.relname",
            {DbValue{std::string(schema)}});
        while (cursor->next()) {
            result.sequences.push_back(expectText(*cursor, 0, "sequence"));
        }
    }

    // PostGIS geometry_columns view (only present when PostGIS is
    // installed; absence is tolerated here, the PostGIS check happens
    // during create-schema).
    try {
        auto cursor = connection.query(
            "SELECT f_table_name, f_geometry_column, type, "
            "coord_dimension, srid "
            "FROM geometry_columns WHERE f_table_schema = $1 "
            "ORDER BY f_table_name, f_geometry_column",
            {DbValue{std::string(schema)}});
        while (cursor->next()) {
            db::IntrospectedGeometryColumn geometry;
            geometry.table = expectText(*cursor, 0, "geometry table");
            geometry.column = expectText(*cursor, 1, "geometry column");
            geometry.type = expectText(*cursor, 2, "geometry type");
            geometry.coordinateDimension =
                static_cast<int>(expectInt(*cursor, 3, "coord dimension"));
            geometry.srid = static_cast<int>(expectInt(*cursor, 4, "srid"));
            tableAt(geometry.table).geometryColumns.push_back(
                std::move(geometry));
        }
    } catch (const Ili2dbError& error) {
        if (error.code() != ErrorCode::DatabaseError) {
            throw;
        }
        // PostGIS not installed: no geometry metadata to report.
    }

    for (const auto& entry : tables) {
        result.tables.push_back(entry.second);
    }
    return result;
}

} // namespace postgres
} // namespace ili2db
