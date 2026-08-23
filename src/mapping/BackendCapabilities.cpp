#include "ili2db/mapping/BackendCapabilities.h"

namespace ili2db {
namespace mapping {

BackendCapabilities postgresCapabilities() {
    BackendCapabilities capabilities;
    capabilities.backendId = "postgres";
    capabilities.maxIdentifierLength = 63;
    capabilities.supportsMultipleGeometryColumns = true;
    capabilities.supportsNativeUuid = true;
    capabilities.supportsArrays = true;
    capabilities.supportsJson = true;
    capabilities.supportsCurvedGeometry = true;
    capabilities.curvedGeometryRequiresExtensionRegistration = false;
    return capabilities;
}

BackendCapabilities geoPackageCapabilities() {
    BackendCapabilities capabilities;
    capabilities.backendId = "gpkg";
    capabilities.maxIdentifierLength = 63;
    capabilities.supportsMultipleGeometryColumns = false;
    capabilities.supportsNativeUuid = false;
    capabilities.supportsArrays = false;
    capabilities.supportsJson = false;
    capabilities.supportsCurvedGeometry = true;
    capabilities.curvedGeometryRequiresExtensionRegistration = true;
    return capabilities;
}

} // namespace mapping
} // namespace ili2db
