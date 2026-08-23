// Unit test: MappingOptions defaults and BackendCapabilities factories
// (08-class-and-api-specification.md §C.11/§C.12).

#include "ili2db/mapping/BackendCapabilities.h"
#include "ili2db/mapping/MappingOptions.h"

#include "../support/TestFramework.h"

#include <string>

using namespace ili2db::mapping;

int main() {
    ili2db::test::TestContext context;

    // Profile defaults: smart2-v1, lossless curves, baskets and transfer ids.
    const MappingOptions defaults;
    TEST_CHECK_EQ(context, defaults.profile,
                  std::string("ili2db-smart2-v1"));
    TEST_CHECK(context,
               defaults.inheritance == InheritanceProfile::Smart2V1);
    TEST_CHECK(context, defaults.arcs == ArcStorage::PreserveCurves);
    TEST_CHECK(context, !defaults.arcTolerance.has_value());
    TEST_CHECK(context, defaults.createForeignKeys);
    TEST_CHECK(context, defaults.createForeignKeyIndexes);
    TEST_CHECK(context, defaults.persistBasket);
    TEST_CHECK(context, defaults.persistDataset);
    TEST_CHECK(context, defaults.persistTransferIds);
    TEST_CHECK(context, !defaults.defaultCrs.has_value());
    TEST_CHECK(context,
               defaults.naming.qualification ==
                   NameQualification::Optimized);
    TEST_CHECK(context, !defaults.naming.maxIdentifierLength.has_value());
    TEST_CHECK(context, defaults.naming.lowerCase);

    // PostgreSQL capabilities.
    const BackendCapabilities postgres = postgresCapabilities();
    TEST_CHECK_EQ(context, postgres.backendId, std::string("postgres"));
    TEST_CHECK(context, postgres.maxIdentifierLength == 63);
    TEST_CHECK(context, postgres.supportsMultipleGeometryColumns);
    TEST_CHECK(context, postgres.supportsNativeUuid);
    TEST_CHECK(context, postgres.supportsCurvedGeometry);
    TEST_CHECK(context,
               !postgres.curvedGeometryRequiresExtensionRegistration);

    // GeoPackage capabilities: no native UUID, one primary geometry column,
    // curved geometry only via the registered Non-Linear Geometry Types
    // Extension.
    const BackendCapabilities gpkg = geoPackageCapabilities();
    TEST_CHECK_EQ(context, gpkg.backendId, std::string("gpkg"));
    TEST_CHECK(context, !gpkg.supportsNativeUuid);
    TEST_CHECK(context, !gpkg.supportsMultipleGeometryColumns);
    TEST_CHECK(context, !gpkg.supportsArrays);
    TEST_CHECK(context, !gpkg.supportsJson);
    TEST_CHECK(context, gpkg.supportsCurvedGeometry);
    TEST_CHECK(context, gpkg.curvedGeometryRequiresExtensionRegistration);

    // A default CrsBinding can be attached.
    MappingOptions withCrs;
    withCrs.defaultCrs = CrsBinding{};
    TEST_CHECK(context, withCrs.defaultCrs.has_value());
    TEST_CHECK_EQ(context, withCrs.defaultCrs->authority,
                  std::string("EPSG"));
    TEST_CHECK(context, withCrs.defaultCrs->code == 0);

    return ili2db::test::exitCode(context);
}
