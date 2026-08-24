#include "ili2db/schema/SchemaLowerer.h"

#include "ili2db/core/Error.h"
#include "ili2db/schema/DataType.h"

#include <algorithm>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace schema {

namespace {

using mapping::ColumnMapping;
using mapping::LogicalColumnKind;
using mapping::StorageGeometryKind;
using mapping::TableMapping;

[[noreturn]] void schemaError(const std::string& message,
                              const std::string& table = {},
                              const std::string& column = {}) {
    ErrorContext context;
    if (!table.empty()) {
        context.table = table;
    }
    if (!column.empty()) {
        context.column = column;
    }
    throw Ili2dbError(ErrorCode::MappingInvariantViolation, message,
                      std::move(context));
}

GeometryKind toGeometryKind(StorageGeometryKind kind) {
    switch (kind) {
    case StorageGeometryKind::Point:
        return GeometryKind::Point;
    case StorageGeometryKind::MultiPoint:
        return GeometryKind::MultiPoint;
    case StorageGeometryKind::LineString:
        return GeometryKind::LineString;
    case StorageGeometryKind::MultiLineString:
        return GeometryKind::MultiLineString;
    case StorageGeometryKind::Polygon:
        return GeometryKind::Polygon;
    case StorageGeometryKind::MultiPolygon:
        return GeometryKind::MultiPolygon;
    case StorageGeometryKind::CircularString:
        return GeometryKind::CircularString;
    case StorageGeometryKind::CompoundCurve:
        return GeometryKind::CompoundCurve;
    case StorageGeometryKind::CurvePolygon:
        return GeometryKind::CurvePolygon;
    case StorageGeometryKind::MultiCurve:
        return GeometryKind::MultiCurve;
    case StorageGeometryKind::MultiSurface:
        return GeometryKind::MultiSurface;
    }
    schemaError("unsupported storage geometry kind");
}

Column lowerColumn(const TableMapping& table,
                   const ColumnMapping& column,
                   Backend backend) {
    Column result;
    result.name = SqlIdentifier(column.sqlName);
    result.nullable = column.nullable && !column.primaryKey;
    if (column.primaryKey) {
        result.nullable = false;
    }

    switch (column.logicalKind) {
    case LogicalColumnKind::Boolean:
        result.type = BooleanType{};
        break;
    case LogicalColumnKind::Int32:
        result.type = Int32Type{};
        break;
    case LogicalColumnKind::Int64:
        result.type = Int64Type{};
        break;
    case LogicalColumnKind::Decimal: {
        DecimalType decimal;
        if (column.decimal.has_value()) {
            decimal.precision = column.decimal->precision;
            decimal.scale = column.decimal->scale;
        }
        result.type = decimal;
        break;
    }
    case LogicalColumnKind::Double:
        result.type = DoubleType{};
        break;
    case LogicalColumnKind::String:
        if (column.maxLength.has_value()) {
            result.type = VarcharType{*column.maxLength};
        } else {
            result.type = TextType{};
        }
        break;
    case LogicalColumnKind::Uuid:
        // GeoPackage has no native UUID type (02-architecture.md §10).
        result.type = backend == Backend::GeoPackage
                          ? DataType{TextType{}}
                          : DataType{UuidType{}};
        break;
    case LogicalColumnKind::Date:
        result.type = DateType{};
        break;
    case LogicalColumnKind::Time:
        result.type = TimeType{};
        break;
    case LogicalColumnKind::Timestamp:
        result.type = TimestampType{};
        break;
    case LogicalColumnKind::Binary:
        result.type = BinaryType{};
        break;
    case LogicalColumnKind::Xml:
        result.type = XmlType{};
        break;
    case LogicalColumnKind::Geometry:
        if (!column.geometry.has_value()) {
            schemaError("geometry column without geometry spec",
                        table.sqlName, column.sqlName);
        }
        result.type = GeometryType{
            toGeometryKind(column.geometry->kind),
            column.geometry->dimension,
            column.geometry->crs.code,
        };
        break;
    }

    if (column.primaryKey) {
        if (!std::holds_alternative<Int64Type>(result.type) &&
            !std::holds_alternative<Int32Type>(result.type)) {
            schemaError("primary key column is not an integer type",
                        table.sqlName, column.sqlName);
        }
        // System t_id columns are auto-generated keys.
        if (const auto* source =
                std::get_if<mapping::SystemColumnSource>(&column.source)) {
            if (source->kind == mapping::SystemColumnKind::InternalId) {
                result.autoIncrement = true;
            }
        }
    }
    return result;
}

} // namespace

std::string geometryKindName(GeometryKind kind) {
    switch (kind) {
    case GeometryKind::Point:
        return "point";
    case GeometryKind::MultiPoint:
        return "multipoint";
    case GeometryKind::LineString:
        return "linestring";
    case GeometryKind::MultiLineString:
        return "multilinestring";
    case GeometryKind::Polygon:
        return "polygon";
    case GeometryKind::MultiPolygon:
        return "multipolygon";
    case GeometryKind::CircularString:
        return "circularstring";
    case GeometryKind::CompoundCurve:
        return "compoundcurve";
    case GeometryKind::CurvePolygon:
        return "curvepolygon";
    case GeometryKind::MultiCurve:
        return "multicurve";
    case GeometryKind::MultiSurface:
        return "multisurface";
    }
    return "geometry";
}

std::string dataTypeName(const DataType& type) {
    return std::visit(
        [](const auto& alternative) -> std::string {
            using T = std::decay_t<decltype(alternative)>;
            if constexpr (std::is_same_v<T, BooleanType>) {
                return "boolean";
            } else if constexpr (std::is_same_v<T, Int32Type>) {
                return "integer";
            } else if constexpr (std::is_same_v<T, Int64Type>) {
                return "bigint";
            } else if constexpr (std::is_same_v<T, DecimalType>) {
                return "numeric";
            } else if constexpr (std::is_same_v<T, DoubleType>) {
                return "double";
            } else if constexpr (std::is_same_v<T, VarcharType>) {
                return "varchar";
            } else if constexpr (std::is_same_v<T, TextType>) {
                return "text";
            } else if constexpr (std::is_same_v<T, UuidType>) {
                return "uuid";
            } else if constexpr (std::is_same_v<T, DateType>) {
                return "date";
            } else if constexpr (std::is_same_v<T, TimeType>) {
                return "time";
            } else if constexpr (std::is_same_v<T, TimestampType>) {
                return "timestamp";
            } else if constexpr (std::is_same_v<T, BinaryType>) {
                return "binary";
            } else if constexpr (std::is_same_v<T, XmlType>) {
                return "xml";
            } else if constexpr (std::is_same_v<T, JsonType>) {
                return "json";
            } else if constexpr (std::is_same_v<T, GeometryType>) {
                return "geometry";
            }
            return "unknown";
        },
        type);
}

Table SchemaLowerer::lowerTable(const TableMapping& table,
                                const mapping::RelationalModel& model) const {
    (void)model;
    Table result;
    result.mappingId = table.id;
    result.name = SqlIdentifier(table.sqlName);

    std::vector<Column> columns;
    columns.reserve(table.columns.size());
    for (const ColumnMapping& column : table.columns) {
        columns.push_back(lowerColumn(table, column, backend_));
    }
    result.columns = std::move(columns);

    for (const ColumnMapping& column : table.columns) {
        if (column.primaryKey) {
            PrimaryKey primaryKey;
            primaryKey.name = table.sqlName + "_pkey";
            primaryKey.columns.push_back(SqlIdentifier(column.sqlName));
            result.primaryKey = std::move(primaryKey);
            break;
        }
    }

    for (const mapping::ForeignKeyMapping& foreignKey : table.foreignKeys) {
        const TableMapping* target = nullptr;
        for (const TableMapping& candidate : model.tables()) {
            if (candidate.id == foreignKey.targetTable) {
                target = &candidate;
                break;
            }
        }
        if (target == nullptr) {
            schemaError("foreign key references unknown table",
                        table.sqlName);
        }
        ForeignKey lowered;
        lowered.name = foreignKey.stableName;
        for (const mapping::ColumnId& source : foreignKey.sourceColumns) {
            const ColumnMapping* sourceColumn = nullptr;
            for (const ColumnMapping& candidate : table.columns) {
                if (candidate.id == source) {
                    sourceColumn = &candidate;
                    break;
                }
            }
            if (sourceColumn == nullptr) {
                schemaError("foreign key references unknown column",
                            table.sqlName);
            }
            lowered.columns.push_back(SqlIdentifier(sourceColumn->sqlName));
        }
        for (const mapping::ColumnId& targetColumnId :
             foreignKey.targetColumns) {
            const ColumnMapping* targetColumn = nullptr;
            for (const ColumnMapping& candidate : target->columns) {
                if (candidate.id == targetColumnId) {
                    targetColumn = &candidate;
                    break;
                }
            }
            if (targetColumn == nullptr) {
                schemaError("foreign key references unknown target column",
                            target->sqlName);
            }
            lowered.referencedColumns.push_back(
                SqlIdentifier(targetColumn->sqlName));
        }
        lowered.referencedTable = SqlIdentifier(target->sqlName);
        result.foreignKeys.push_back(std::move(lowered));
    }

    for (const mapping::IndexMapping& index : table.indexes) {
        Index lowered;
        lowered.name = index.stableName;
        for (const mapping::ColumnId& columnId : index.columns) {
            const ColumnMapping* column = nullptr;
            for (const ColumnMapping& candidate : table.columns) {
                if (candidate.id == columnId) {
                    column = &candidate;
                    break;
                }
            }
            if (column == nullptr) {
                schemaError("index references unknown column",
                            table.sqlName);
            }
            lowered.columns.push_back(SqlIdentifier(column->sqlName));
        }
        lowered.unique = index.unique;
        lowered.kind = index.spatial ? IndexKind::Spatial : IndexKind::Btree;
        result.indexes.push_back(std::move(lowered));
    }

    return result;
}

Schema SchemaLowerer::lower(const mapping::RelationalModel& model) const {
    Schema schema;
    schema.tables.reserve(model.tables().size() + 10);

    std::vector<Table> lowered;
    lowered.reserve(model.tables().size());
    for (const TableMapping& table : model.tables()) {
        lowered.push_back(lowerTable(table, model));
    }

    // Java-compatible shared t_id sequence (05 §4, ADR-0003): every
    // object-like table.s t_id defaults to nextval('t_ili2db_seq'). The
    // text literal resolves at runtime, so statement order does not
    // matter. Metadata table ids are plain bigint (Java writes them
    // explicitly).
    bool needsSequence = false;
    for (Table& table : lowered) {
        if (!table.mappingId.has_value()) {
            continue;
        }
        for (Column& column : table.columns) {
            if (column.autoIncrement) {
                column.defaultExpression =
                    std::string("nextval('t_ili2db_seq')");
                needsSequence = true;
                break;
            }
        }
    }
    if (needsSequence) {
        Sequence sequence;
        sequence.name = SqlIdentifier("t_ili2db_seq");
        schema.sequences.push_back(sequence);
    }

    // Deterministic topological order by foreign key dependencies: the
    // referenced table must exist before the referencing one at CREATE
    // time in PostgreSQL (and SQLite behaves the same). Stable tie-break
    // by the original planner order keeps DDL deterministic
    // (02-architecture.md §14).
    std::vector<std::size_t> order;
    order.reserve(lowered.size());
    std::vector<bool> placed(lowered.size(), false);
    while (order.size() < lowered.size()) {
        bool progress = false;
        for (std::size_t index = 0; index < lowered.size(); ++index) {
            if (placed[index]) {
                continue;
            }
            bool ready = true;
            for (const ForeignKey& foreignKey : lowered[index].foreignKeys) {
                for (std::size_t target = 0; target < lowered.size();
                     ++target) {
                    if (target != index &&
                        lowered[target].name ==
                            foreignKey.referencedTable &&
                        !placed[target]) {
                        ready = false;
                        break;
                    }
                }
                if (!ready) {
                    break;
                }
            }
            if (ready) {
                order.push_back(index);
                placed[index] = true;
                progress = true;
            }
        }
        if (!progress) {
            // Cyclic foreign keys: keep the remaining tables in original
            // order (the dialect renders them; the backend reports the
            // cycle).
            for (std::size_t index = 0; index < lowered.size(); ++index) {
                if (!placed[index]) {
                    order.push_back(index);
                }
            }
            break;
        }
    }

    for (const std::size_t index : order) {
        schema.tables.push_back(std::move(lowered[index]));
    }

    std::vector<Table> metadataTables = metadataTableDefinitions();
    for (Table& table : metadataTables) {
        schema.tables.push_back(std::move(table));
    }
    return schema;
}

std::vector<Table> metadataTableDefinitions() {
    // Column names are lower-case on purpose: Java ili2db creates these
    // tables with unquoted camelCase identifiers which PostgreSQL folds to
    // lower case, so the catalog form of both implementations is identical
    // (interoperability with Java readers/writers, 05-database-backends.md
    // §8–§12).
    const auto column = [](const char* name, DataType type,
                           bool nullable = true) {
        Column result;
        result.name = SqlIdentifier(name);
        result.type = std::move(type);
        result.nullable = nullable;
        return result;
    };
    const auto text = [] { return DataType{TextType{}}; };
    const auto bigint = [] { return DataType{Int64Type{}}; };

    std::vector<Table> tables;

    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_settings");
        table.columns = {column("tag", text(), false),
                         column("settingvalue", text())};
        PrimaryKey primaryKey;
        primaryKey.name = "t_ili2db_settings_pkey";
        primaryKey.columns = {SqlIdentifier("tag")};
        table.primaryKey = std::move(primaryKey);
        tables.push_back(std::move(table));
    }
    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_trafo");
        table.columns = {column("iliklassname", text(), false),
                         column("iliattributename", text(), false),
                         column("tagname", text(), false),
                         column("tagvalue", text())};
        tables.push_back(std::move(table));
    }
    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_classname");
        table.columns = {column("iliname", text(), false),
                         column("sqlname", text(), false),
                         column("ignoremapping", text())};
        tables.push_back(std::move(table));
    }
    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_attrname");
        table.columns = {column("iliname", text(), false),
                         column("sqlname", text(), false),
                         column("owner", text()),
                         column("target", text()),
                         column("colowner", text())};
        tables.push_back(std::move(table));
    }
    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_inheritance");
        table.columns = {column("thisclass", text(), false),
                         column("superclass", text(), false)};
        tables.push_back(std::move(table));
    }
    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_model");
        table.columns = {column("file", text(), false),
                         column("iliversion", text()),
                         column("modelname", text()),
                         column("content", text()),
                         column("importdate", text())};
        tables.push_back(std::move(table));
    }
    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_dataset");
        table.columns = {column("t_id", bigint(), false),
                         column("datasetname", text(), false)};
        PrimaryKey primaryKey;
        primaryKey.name = "t_ili2db_dataset_pkey";
        primaryKey.columns = {SqlIdentifier("t_id")};
        table.primaryKey = std::move(primaryKey);
        UniqueConstraint unique;
        unique.name = "t_ili2db_dataset_name_key";
        unique.columns = {SqlIdentifier("datasetname")};
        table.uniques.push_back(std::move(unique));
        tables.push_back(std::move(table));
    }
    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_basket");
        table.columns = {column("t_id", bigint(), false),
                         column("dataset", bigint(), false),
                         column("topic", text()),
                         column("t_ili_tid", text()),
                         column("attachmentkey", text()),
                         column("domains", text())};
        PrimaryKey primaryKey;
        primaryKey.name = "t_ili2db_basket_pkey";
        primaryKey.columns = {SqlIdentifier("t_id")};
        table.primaryKey = std::move(primaryKey);
        tables.push_back(std::move(table));
    }
    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_table_prop");
        table.columns = {column("tablename", text(), false),
                         column("tag", text(), false),
                         column("value", text())};
        tables.push_back(std::move(table));
    }
    {
        Table table;
        table.name = SqlIdentifier("t_ili2db_column_prop");
        table.columns = {column("tablename", text(), false),
                         column("columnname", text(), false),
                         column("tag", text(), false),
                         column("value", text())};
        tables.push_back(std::move(table));
    }

    std::sort(tables.begin(), tables.end(),
              [](const Table& left, const Table& right) {
                  return left.name < right.name;
              });
    return tables;
}

} // namespace schema
} // namespace ili2db
