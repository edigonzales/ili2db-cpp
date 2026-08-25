#include "ili2db/gpkg/GeoPackageCatalogWriter.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"

#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace ili2db {
namespace gpkg {

namespace {

using db::DbValue;

[[noreturn]] void gpkgError(const std::string& message) {
    throw Ili2dbError(ErrorCode::DatabaseError, message);
}

bool srsExists(db::Connection& connection, int epsg) {
    auto cursor = connection.query(
        "SELECT 1 FROM gpkg_spatial_ref_sys WHERE srs_id = ?",
        {DbValue{static_cast<std::int64_t>(epsg)}});
    return cursor->next();
}

/// Non-linear geometry types: gpkg_geom_<name> extension registration
/// per the GeoPackage Non-Linear Geometry Types extension.
const char* extensionNameFor(std::string_view typeName) {
    if (typeName == "CIRCULARSTRING") {
        return "gpkg_geom_circularstring";
    }
    if (typeName == "COMPOUNDCURVE") {
        return "gpkg_geom_compoundcurve";
    }
    if (typeName == "CURVEPOLYGON") {
        return "gpkg_geom_curvepolygon";
    }
    if (typeName == "MULTICURVE") {
        return "gpkg_geom_multicurve";
    }
    if (typeName == "MULTISURFACE") {
        return "gpkg_geom_multisurface";
    }
    return nullptr;
}

} // namespace

void GeoPackageCatalogWriter::registerTable(
    db::Connection& connection, std::string_view tableName,
    std::string_view dataType, std::string_view identifier,
    int srsId) const {
    if (dataType == "features") {
        auto statement = connection.prepare(
            "gpkg_register_table",
            "INSERT INTO gpkg_contents (table_name, data_type, "
            "identifier, srs_id) VALUES (?, ?, ?, ?)");
        statement->execute(
            {DbValue{std::string(tableName)},
             DbValue{std::string(dataType)},
             DbValue{std::string(identifier)},
             DbValue{static_cast<std::int64_t>(srsId)}});
    } else {
        auto statement = connection.prepare(
            "gpkg_register_table",
            "INSERT INTO gpkg_contents (table_name, data_type, "
            "identifier) VALUES (?, ?, ?)");
        statement->execute(
            {DbValue{std::string(tableName)},
             DbValue{std::string(dataType)},
             DbValue{std::string(identifier)}});
    }
}

void GeoPackageCatalogWriter::registerGeometry(
    db::Connection& connection, std::string_view tableName,
    std::string_view columnName, std::string_view geometryTypeName,
    int srsId, int coordinateDimension) const {
    ensureSrs(connection, srsId);
    auto statement = connection.prepare(
        "gpkg_register_geometry",
        "INSERT INTO gpkg_geometry_columns (table_name, column_name, "
        "geometry_type_name, srs_id, z, m) VALUES (?, ?, ?, ?, ?, ?)");
    statement->execute(
        {DbValue{std::string(tableName)},
         DbValue{std::string(columnName)},
         DbValue{std::string(geometryTypeName)},
         DbValue{static_cast<std::int64_t>(srsId)},
         DbValue{static_cast<std::int64_t>(coordinateDimension == 3 ? 1
                                                                   : 0)},
         DbValue{static_cast<std::int64_t>(0)}});

    if (const char* extension = extensionNameFor(geometryTypeName)) {
        auto extensionStatement = connection.prepare(
            "gpkg_register_extension",
            "INSERT INTO gpkg_extensions (table_name, column_name, "
            "extension_name, definition, scope) VALUES (?, ?, ?, ?, ?)");
        extensionStatement->execute(
            {DbValue{std::string(tableName)},
             DbValue{std::string(columnName)},
             DbValue{extension},
             DbValue{std::string(
                 "http://www.geopackage.org/spec/#extension_geometry_types")},
             DbValue{std::string("read-write")}});
    }
}

void GeoPackageCatalogWriter::ensureSrs(db::Connection& connection,
                                        int epsg) const {
    if (epsg <= 0 || srsExists(connection, epsg)) {
        return;
    }
    auto statement = connection.prepare(
        "gpkg_ensure_srs",
        "INSERT INTO gpkg_spatial_ref_sys (srs_name, srs_id, "
        "organization, organization_coordsys_id, definition) "
        "VALUES (?, ?, 'EPSG', ?, 'undefined')");
    statement->execute(
        {DbValue{std::string("EPSG:") + std::to_string(epsg)},
         DbValue{static_cast<std::int64_t>(epsg)},
         DbValue{static_cast<std::int64_t>(epsg)}});
}

} // namespace gpkg
} // namespace ili2db
