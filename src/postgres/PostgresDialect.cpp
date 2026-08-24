#include "ili2db/postgres/PostgresDialect.h"

#include "ili2db/core/Error.h"
#include "ili2db/postgres/PostgisGeometryBinder.h"
#include "ili2db/schema/DataType.h"

#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace postgres {

namespace {

using schema::Column;
using schema::DataType;
using schema::GeometryKind;
using schema::GeometryType;
using schema::Index;
using schema::IndexKind;
using schema::SqlIdentifier;
using schema::Table;

[[noreturn]] void unsupported(const std::string& what) {
    throw Ili2dbError(ErrorCode::UnsupportedFeature, what);
}

std::string upperGeometryKindName(GeometryKind kind) {
    std::string name = schema::geometryKindName(kind);
    for (char& character : name) {
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    return name;
}

std::string identifierList(const std::vector<SqlIdentifier>& identifiers,
                           const PostgresDialect& dialect) {
    std::string result;
    for (const SqlIdentifier& identifier : identifiers) {
        if (!result.empty()) {
            result += ", ";
        }
        result += dialect.quoteIdentifier(identifier.name());
    }
    return result;
}

} // namespace

std::string PostgresDialect::quoteIdentifier(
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

std::string PostgresDialect::quoteLiteral(std::string_view value) {
    std::string result = "'";
    for (const char character : value) {
        if (character == '\'') {
            result += "''";
        } else {
            result += character;
        }
    }
    result += "'";
    return result;
}

std::string PostgresDialect::placeholder(std::size_t index) const {
    return "$" + std::to_string(index);
}

std::string PostgresDialect::typeName(const DataType& type) const {
    return std::visit(
        [&](const auto& alternative) -> std::string {
            using T = std::decay_t<decltype(alternative)>;
            if constexpr (std::is_same_v<T, schema::BooleanType>) {
                return "boolean";
            } else if constexpr (std::is_same_v<T, schema::Int32Type>) {
                return "integer";
            } else if constexpr (std::is_same_v<T, schema::Int64Type>) {
                return "bigint";
            } else if constexpr (std::is_same_v<T, schema::DecimalType>) {
                return "numeric(" + std::to_string(alternative.precision) +
                       "," + std::to_string(alternative.scale) + ")";
            } else if constexpr (std::is_same_v<T, schema::DoubleType>) {
                return "double precision";
            } else if constexpr (std::is_same_v<T, schema::VarcharType>) {
                return "varchar(" + std::to_string(alternative.length) + ")";
            } else if constexpr (std::is_same_v<T, schema::TextType>) {
                return "text";
            } else if constexpr (std::is_same_v<T, schema::UuidType>) {
                return "uuid";
            } else if constexpr (std::is_same_v<T, schema::DateType>) {
                return "date";
            } else if constexpr (std::is_same_v<T, schema::TimeType>) {
                return "time";
            } else if constexpr (std::is_same_v<T, schema::TimestampType>) {
                return alternative.withTimeZone ? "timestamp with time zone"
                                                : "timestamp";
            } else if constexpr (std::is_same_v<T, schema::BinaryType>) {
                return "bytea";
            } else if constexpr (std::is_same_v<T, schema::XmlType>) {
                return "xml";
            } else if constexpr (std::is_same_v<T, schema::JsonType>) {
                return "jsonb";
            } else if constexpr (std::is_same_v<T, GeometryType>) {
                return geometryTypeName(alternative);
            }
            unsupported("PostgresDialect: unsupported schema data type");
        },
        type);
}

std::string PostgresDialect::geometryTypeName(
    const GeometryType& type) const {
    std::string kind = upperGeometryKindName(type.kind);
    if (type.dimension == 3) {
        kind += "Z";
    }
    std::string result = "geometry(" + kind;
    if (type.srid > 0) {
        result += "," + std::to_string(type.srid);
    }
    result += ")";
    return result;
}

std::vector<schema::SqlStatement> PostgresDialect::renderCreate(
    const schema::Schema& schema) const {
    std::vector<schema::SqlStatement> statements;

    // Sequences first: DEFAULT nextval('t_ili2db_seq') expressions are
    // coerced to regclass when the CREATE TABLE statement is parsed, so
    // the sequence must already exist (Java emits it the same way).
    for (const schema::Sequence& sequence : schema.sequences) {
        statements.push_back(schema::SqlStatement{
            "CREATE SEQUENCE " + quoteIdentifier(sequence.name.name())});
    }

    for (const Table& table : schema.tables) {
        std::string sql = "CREATE TABLE " + quoteIdentifier(table.name.name()) +
                          " (";
        std::string body;
        for (const Column& column : table.columns) {
            if (!body.empty()) {
                body += ", ";
            }
            body += quoteIdentifier(column.name.name());
            if (column.autoIncrement) {
                // Java-compatible: t_id is a plain bigint whose default is
                // the shared nextval('t_ili2db_seq') expression set by the
                // lowerer (05 §4, ADR-0003) — never bigserial.
                const auto* integer =
                    std::get_if<schema::Int64Type>(&column.type);
                if (integer == nullptr) {
                    unsupported("PostgresDialect: autoIncrement requires "
                                "Int64 column");
                }
                body += " bigint";
            } else {
                body += " " + typeName(column.type);
            }
            if (!column.nullable) {
                body += " NOT NULL";
            }
            if (column.defaultExpression.has_value()) {
                body += " DEFAULT " + *column.defaultExpression;
            }
        }
        if (!table.primaryKey.columns.empty()) {
            if (!body.empty()) {
                body += ", ";
            }
            body += "CONSTRAINT " +
                    quoteIdentifier(table.primaryKey.name.value_or(
                        table.name.name() + "_pkey")) +
                    " PRIMARY KEY (" +
                    identifierList(table.primaryKey.columns, *this) + ")";
        }
        for (const schema::UniqueConstraint& unique : table.uniques) {
            if (!body.empty()) {
                body += ", ";
            }
            body += "CONSTRAINT " + quoteIdentifier(unique.name) +
                    " UNIQUE (" + identifierList(unique.columns, *this) + ")";
        }
        for (const schema::CheckConstraint& check : table.checks) {
            if (!body.empty()) {
                body += ", ";
            }
            body += "CONSTRAINT " + quoteIdentifier(check.name) + " CHECK (" +
                    check.expression + ")";
        }
        for (const schema::ForeignKey& foreignKey : table.foreignKeys) {
            if (!body.empty()) {
                body += ", ";
            }
            body += "CONSTRAINT " + quoteIdentifier(foreignKey.name) +
                    " FOREIGN KEY (" +
                    identifierList(foreignKey.columns, *this) +
                    ") REFERENCES " +
                    quoteIdentifier(foreignKey.referencedTable.name()) + " (" +
                    identifierList(foreignKey.referencedColumns, *this) + ")";
        }
        sql += body + ")";
        statements.push_back(schema::SqlStatement{std::move(sql)});

        if (table.comment.has_value()) {
            statements.push_back(schema::SqlStatement{
                "COMMENT ON TABLE " + quoteIdentifier(table.name.name()) +
                " IS " + quoteLiteral(*table.comment)});
        }
        for (const Column& column : table.columns) {
            if (column.comment.has_value()) {
                statements.push_back(schema::SqlStatement{
                    "COMMENT ON COLUMN " + quoteIdentifier(table.name.name()) +
                    "." + quoteIdentifier(column.name.name()) + " IS " +
                    quoteLiteral(*column.comment)});
            }
        }
    }

    for (const Table& table : schema.tables) {
        for (const Index& index : table.indexes) {
            std::string sql = "CREATE ";
            if (index.unique) {
                sql += "UNIQUE ";
            }
            sql += "INDEX " + quoteIdentifier(index.name) + " ON " +
                   quoteIdentifier(table.name.name());
            if (index.kind == IndexKind::Spatial) {
                sql += " USING GIST";
            }
            sql += " (" + identifierList(index.columns, *this) + ")";
            statements.push_back(schema::SqlStatement{std::move(sql)});
        }
    }

    return statements;
}

std::string PostgresDialect::renderInsert(
    const mapping::TableMapping& table) const {
    // Parameter order follows TableMapping.columns (04 §16); geometry
    // columns consume exactly one binary parameter through the PostGIS
    // function expression with the mapped SRID (05 §5.5).
    const PostgisGeometryBinder binder;
    std::string columns;
    std::string values;
    std::size_t parameter = 1;
    for (const mapping::ColumnMapping& column : table.columns) {
        if (!columns.empty()) {
            columns += ", ";
            values += ", ";
        }
        columns += quoteIdentifier(column.sqlName);
        if (column.logicalKind == mapping::LogicalColumnKind::Geometry) {
            int srid = 0;
            if (column.geometry.has_value()) {
                srid = column.geometry->crs.code;
            }
            values += binder.insertExpression(parameter, srid);
        } else {
            values += placeholder(parameter);
        }
        ++parameter;
    }
    return "INSERT INTO " + quoteIdentifier(table.sqlName) + " (" + columns +
           ") VALUES (" + values + ")";
}

std::string PostgresDialect::renderColumnUpdate(
    const mapping::TableMapping& table,
    const mapping::ColumnMapping& column) const {
    // UPDATE <table> SET <column> = $1 WHERE <t_id> = $2 — patches a
    // previously deferred internal reference (04 §13.2). The row is
    // identified by its own T_Id.
    const auto internalId =
        table.systemColumn(mapping::SystemColumnKind::InternalId);
    if (!internalId.has_value()) {
        throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                          "reference source table has no T_Id column");
    }
    const mapping::ColumnMapping& idColumn = table.column(*internalId);
    return "UPDATE " + quoteIdentifier(table.sqlName) + " SET " +
           quoteIdentifier(column.sqlName) + " = $1 WHERE " +
           quoteIdentifier(idColumn.sqlName) + " = $2";
}

} // namespace postgres
} // namespace ili2db
