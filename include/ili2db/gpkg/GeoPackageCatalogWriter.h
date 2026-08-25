#pragma once

// GeoPackageCatalogWriter — registers feature/attribute tables and their
// geometry columns in the gpkg_* container tables (05-database-backends.md
// §6.5, 08-class-and-api-specification.md §I.64). Non-linear geometry
// types register the standardized GeoPackage Non-Linear Geometry Types
// extension in gpkg_extensions (05 §6.4).

#include "ili2db/db/Connection.h"

#include <string_view>

namespace ili2db {
namespace gpkg {

class GeoPackageCatalogWriter final {
public:
    /// Registers a data table in gpkg_contents (data_type 'features' or
    /// 'attributes').
    void registerTable(db::Connection& connection,
                       std::string_view tableName,
                       std::string_view dataType,
                       std::string_view identifier,
                       int srsId) const;

    /// Registers one geometry column in gpkg_geometry_columns plus the
    /// gpkg_extensions entries for non-linear geometry types.
    void registerGeometry(db::Connection& connection,
                          std::string_view tableName,
                          std::string_view columnName,
                          std::string_view geometryTypeName,
                          int srsId, int coordinateDimension) const;

    /// Ensures an SRS row (05 §6.5; the pinned profile only binds EPSG
    /// codes; the definition is recorded as 'undefined' until an EPSG
    /// registry integration, GDAL tolerates it).
    void ensureSrs(db::Connection& connection, int epsg) const;
};

} // namespace gpkg
} // namespace ili2db
