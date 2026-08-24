#pragma once

// PostgresDialect — PostgreSQL/PostGIS DDL and SQL rendering
// (08-class-and-api-specification.md §H.57, 05-database-backends.md §5.4).
//
// Pure SQL generation: no libpq types, no connection. PostGIS typmods keep
// the SQL/MM curved geometry kinds so INTERLIS arcs survive losslessly
// (05-database-backends.md §5.4/§5.5).

#include "ili2db/schema/SqlDialect.h"

#include <string>

namespace ili2db {
namespace postgres {

class PostgresDialect final : public schema::SqlDialect {
public:
    std::vector<schema::SqlStatement> renderCreate(
        const schema::Schema& schema) const override;
    std::string renderInsert(
        const mapping::TableMapping& table) const override;
    std::string renderColumnUpdate(
        const mapping::TableMapping& table,
        const mapping::ColumnMapping& column) const override;
    std::string quoteIdentifier(std::string_view identifier) const override;
    std::string placeholder(std::size_t index) const override;

    /// PostgreSQL type name for a schema IR data type (without geometry
    /// typmod; geometry columns are rendered by renderColumnType).
    std::string typeName(const schema::DataType& type) const;

    /// Full column type including PostGIS typmod, e.g.
    /// "geometry(POINT,2056)" or "geometry(COMPOUNDCURVEZ,2056)".
    std::string geometryTypeName(const schema::GeometryType& type) const;

    static std::string quoteLiteral(std::string_view value);
};

} // namespace postgres
} // namespace ili2db
