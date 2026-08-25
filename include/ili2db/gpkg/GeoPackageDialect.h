#pragma once

// GeoPackageDialect — SQLite DDL/SQL rendering for GeoPackage
// (08-class-and-api-specification.md §I.62). Geometry columns are plain
// BLOBs (the GeoPackageBinary encoding is the transfer layer's contract);
// the gpkg_geometry_columns metadata is written by
// GeoPackageCatalogWriter, never by this dialect.

#include "ili2db/schema/SqlDialect.h"

#include <string>

namespace ili2db {
namespace gpkg {

class GeoPackageDialect final : public schema::SqlDialect {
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
};

} // namespace gpkg
} // namespace ili2db
