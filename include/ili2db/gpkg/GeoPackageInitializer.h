#pragma once

// GeoPackageInitializer — creates/verifies the mandatory GeoPackage
// container tables (05-database-backends.md §6.2/§6.3,
// 08-class-and-api-specification.md §I.61). Implemented against the OGC
// GeoPackage 1.3 core, not copied from Java.

#include "ili2db/db/Connection.h"

#include <string_view>

namespace ili2db {
namespace gpkg {

class GeoPackageInitializer final {
public:
    /// Creates the mandatory container tables (gpkg_spatial_ref_sys,
    /// gpkg_contents, gpkg_geometry_columns, gpkg_extensions) and sets
    /// application_id/user_version for a new file. Must run inside a
    /// transaction.
    void initialize(db::Connection& connection) const;

    /// Verifies an existing file: the application_id must mark a
    /// GeoPackage container (a foreign SQLite file is never silently
    /// overwritten, 05 §6.2).
    void verifyExisting(db::Connection& connection) const;

    static constexpr int kApplicationId = 0x47504B47;  // "GPKG"
    static constexpr int kUserVersion = 10300;         // GeoPackage 1.3
};

} // namespace gpkg
} // namespace ili2db
