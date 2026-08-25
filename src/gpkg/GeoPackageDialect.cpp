#include "ili2db/gpkg/GeoPackageDialect.h"

#include "ili2db/core/Error.h"
#include "ili2db/schema/DataType.h"

#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace gpkg {

namespace {

using schema::Column;
using schema::DataType;
using schema::GeometryType;
using schema::IndexKind;
using schema::Table;

[[noreturn]] void unsupported(const std::string& what) {
    throw Ili2dbError(ErrorCode::UnsupportedFeature, what);
}

std::string typeName(const DataType& type) {
    return std::visit(
        [](const auto& alternative) -> std::string {
            using T = std::decay_t<decltype(alternative)>;
            if constexpr (std::is_same_v<T, schema::BooleanType>) {
                // GeoPackage BOOLEAN = INTEGER 0/1.
                return "INTEGER";
            } else if constexpr (std::is_same_v<T, schema::Int32Type> ||
                                 std::is_same_v<T, schema::Int64Type>) {
                return "INTEGER";
            } else if constexpr (std::is_same_v<T, schema::DoubleType>) {
                return "REAL";
            } else if constexpr (std::is_same_v<T, schema::DecimalType>) {
                // Lossless decimal storage (text transport).
                return "TEXT";
            } else if constexpr (std::is_same_v<T, schema::VarcharType> ||
                                 std::is_same_v<T, schema::TextType>) {
                return "TEXT";
            } else if constexpr (std::is_same_v<T, schema::UuidType>) {
                return "TEXT";
            } else if constexpr (std::is_same_v<T, schema::DateType> ||
                                 std::is_same_v<T, schema::TimeType> ||
                                 std::is_same_v<T, schema::TimestampType>) {
                return "TEXT";
            } else if constexpr (std::is_same_v<T, schema::BinaryType>) {
                return "BLOB";
            } else if constexpr (std::is_same_v<T, schema::XmlType> ||
                                 std::is_same_v<T, schema::JsonType>) {
                return "TEXT";
            } else if constexpr (std::is_same_v<T, GeometryType>) {
                return "BLOB";
            }
            unsupported("GeoPackageDialect: unsupported schema data type");
        },
        type);
}

std::string identifierList(const std::vector<schema::SqlIdentifier>& columns,
                           const GeoPackageDialect& dialect) {
    std::string result;
    for (const auto& column : columns) {
        if (!result.empty()) {
            result += ", ";
        }
        result += dialect.quoteIdentifier(column.name());
    }
    return result;
}

} // namespace

std::string GeoPackageDialect::quoteIdentifier(
    std::string_view identifier) const {
    std::string result = "\"";
    for (const char character : identifier) {
        result += character;
        if (character == '"') {
            result += '"';
        }
    }
    result += '"';
    return result;
}

std::string GeoPackageDialect::placeholder(std::size_t /*index*/) const {
    return "?";
}

std::vector<schema::SqlStatement> GeoPackageDialect::renderCreate(
    const schema::Schema& schema) const {
    std::vector<schema::SqlStatement> statements;

    for (const Table& table : schema.tables) {
        std::string sql =
            "CREATE TABLE " + quoteIdentifier(table.name.name()) + " (";
        std::string body;
        bool hasAutoIncrement = false;
        for (const Column& column : table.columns) {
            if (!body.empty()) {
                body += ", ";
            }
            body += quoteIdentifier(column.name.name());
            if (column.autoIncrement) {
                body += " INTEGER PRIMARY KEY AUTOINCREMENT";
                hasAutoIncrement = true;
            } else {
                body += " " + typeName(column.type);
                if (!column.nullable) {
                    body += " NOT NULL";
                }
            }
        }
        if (!hasAutoIncrement && !table.primaryKey.columns.empty()) {
            if (!body.empty()) {
                body += ", ";
            }
            body += "PRIMARY KEY (" +
                    identifierList(table.primaryKey.columns, *this) + ")";
        }
        // Foreign keys as table constraints (SQLite requires them inside
        // CREATE TABLE to enforce them).
        for (const schema::ForeignKey& foreignKey : table.foreignKeys) {
            if (!body.empty()) {
                body += ", ";
            }
            std::string columns;
            for (const auto& column : foreignKey.columns) {
                if (!columns.empty()) {
                    columns += ", ";
                }
                columns += quoteIdentifier(column.name());
            }
            std::string referenced;
            for (const auto& column : foreignKey.referencedColumns) {
                if (!referenced.empty()) {
                    referenced += ", ";
                }
                referenced += quoteIdentifier(column.name());
            }
            body += "FOREIGN KEY (" + columns + ") REFERENCES " +
                    quoteIdentifier(foreignKey.referencedTable.name()) +
                    " (" + referenced + ")";
        }
        sql += body + ")";
        statements.push_back(schema::SqlStatement{std::move(sql)});

        for (const schema::Index& index : table.indexes) {
            std::string indexSql = "CREATE ";
            if (index.unique) {
                indexSql += "UNIQUE ";
            }
            indexSql += "INDEX " + quoteIdentifier(index.name) + " ON " +
                        quoteIdentifier(table.name.name()) + " (";
            std::string columns;
            for (const auto& column : index.columns) {
                if (!columns.empty()) {
                    columns += ", ";
                }
                columns += quoteIdentifier(column.name());
            }
            indexSql += columns + ")";
            (void)index.kind;  // SQLite has no GiST; spatial indexes are
                               // provided by the GeoPackage RTree later.
            statements.push_back(schema::SqlStatement{std::move(indexSql)});
        }
    }
    return statements;
}

std::string GeoPackageDialect::renderInsert(
    const mapping::TableMapping& table) const {
    std::string columns;
    std::string values;
    std::size_t parameter = 1;
    for (const mapping::ColumnMapping& column : table.columns) {
        if (!columns.empty()) {
            columns += ", ";
            values += ", ";
        }
        columns += quoteIdentifier(column.sqlName);
        values += placeholder(parameter);
        ++parameter;
    }
    return "INSERT INTO " + quoteIdentifier(table.sqlName) + " (" + columns +
           ") VALUES (" + values + ")";
}

std::string GeoPackageDialect::renderColumnUpdate(
    const mapping::TableMapping& table,
    const mapping::ColumnMapping& column) const {
    const auto internalId =
        table.systemColumn(mapping::SystemColumnKind::InternalId);
    if (!internalId.has_value()) {
        throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                          "reference source table has no T_Id column");
    }
    return "UPDATE " + quoteIdentifier(table.sqlName) + " SET " +
           quoteIdentifier(column.sqlName) + " = ? WHERE " +
           quoteIdentifier(table.column(*internalId).sqlName) + " = ?";
}

} // namespace gpkg
} // namespace ili2db
