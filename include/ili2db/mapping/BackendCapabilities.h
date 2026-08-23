#pragma once

// Backend capabilities keep the mapping core database-neutral while knowing
// the physical limits that influence planning decisions
// (02-architecture.md §10, 08-class-and-api-specification.md §C.12).

#include <cstddef>
#include <string>

namespace ili2db {
namespace mapping {

struct BackendCapabilities final {
    std::string backendId;
    std::size_t maxIdentifierLength = 63;
    bool supportsMultipleGeometryColumns = true;
    bool supportsNativeUuid = true;
    bool supportsArrays = false;
    bool supportsJson = false;
    bool supportsCurvedGeometry = false;
    bool curvedGeometryRequiresExtensionRegistration = false;
};

/// PostgreSQL/PostGIS: native UUID, multiple geometry columns, curved
/// geometry without extension registration.
BackendCapabilities postgresCapabilities();

/// GeoPackage/SQLite: native curved geometry via the standardized
/// Non-Linear Geometry Types Extension (registration required), no native
/// UUID, one primary geometry column per feature table.
BackendCapabilities geoPackageCapabilities();

} // namespace mapping
} // namespace ili2db
