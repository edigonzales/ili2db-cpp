// Unit test: geometry mapping (phase 4): storage kinds per line forms,
// CRS binding (epsg meta attribute / default-crs / fail closed), secondary
// geometry tables on GeoPackage, dimensions.

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/mapping/RelationalModel.h"

#include "../support/ModelTestUtil.h"
#include "../support/TestFramework.h"

#include <string>
#include <variant>

using namespace ili2db;
using namespace ili2db::mapping;

namespace {

const std::string kGeometryModel =
    ili2db::test::modelHead("GeomModel", "2.3") +
    R"(
  DOMAIN
    !!@ epsg=21781
    Coord2 = COORD 2460000.000 .. 2870000.000 [m], 1045000.000 .. 1310000.000 [m];
    !!@ epsg=21781
    Coord3 = COORD 2460000.000 .. 2870000.000 [m], 1045000.000 .. 1310000.000 [m], 0.000 .. 5000.000 [m];

  TOPIC Objects =
    CLASS Geo =
      point : Coord2;
      point3 : Coord3;
      straight : POLYLINE WITH (STRAIGHTS) VERTEX Coord2;
      curved : POLYLINE WITH (STRAIGHTS, ARCS) VERTEX Coord2;
      surface : SURFACE WITH (STRAIGHTS) VERTEX Coord2;
      curvedSurface : SURFACE WITH (STRAIGHTS, ARCS) VERTEX Coord2;
      area : AREA WITH (STRAIGHTS) VERTEX Coord2;
      multiSurface : MULTISURFACE WITH (STRAIGHTS) VERTEX Coord2;
    END Geo;
  END Objects;
END GeomModel.
)";

const std::string kTwoGeometries =
    ili2db::test::modelHead("TwoGeomModel", "2.3") +
    R"(
  DOMAIN
    !!@ epsg=21781
    Coord2 = COORD 2460000.000 .. 2870000.000 [m], 1045000.000 .. 1310000.000 [m];

  TOPIC Objects =
    CLASS Geo =
      position : Coord2;
      refPoint : Coord2;
    END Geo;
  END Objects;
END TwoGeomModel.
)";

const std::string kNoCrsModel =
    ili2db::test::modelHead("NoCrsModel", "2.3") +
    R"(
  DOMAIN
    Coord2 = COORD 2460000.000 .. 2870000.000 [m], 1045000.000 .. 1310000.000 [m];

  TOPIC Objects =
    CLASS Geo =
      point : Coord2;
    END Geo;
  END Objects;
END NoCrsModel.
)";

RelationalModel plan(const std::string& model, const std::string& uri,
                     BackendCapabilities capabilities,
                     const MappingOptions& options = {}) {
    ili2db::test::CompiledModel compiled(uri, model);
    if (!compiled.success()) {
        throw ili2db::Ili2dbError(ili2db::ErrorCode::InvalidModel,
                                  "test model does not compile");
    }
    MappingPlanner planner(compiled.modelView(), options, capabilities);
    return planner.plan();
}

} // namespace

int main() {
    ili2db::test::TestContext context;

    // -- storage kinds + dimensions + CRS ---------------------------------
    {
        const RelationalModel relational =
            plan(kGeometryModel, "GeomModel.ili", postgresCapabilities());
        const TableMapping& table = relational.tables()[0];
        TEST_CHECK_EQ(context, table.sqlName, std::string("geo"));

        std::size_t geometryColumns = 0;
        for (const ColumnMapping& column : table.columns) {
            if (column.logicalKind != LogicalColumnKind::Geometry) {
                continue;
            }
            ++geometryColumns;
            TEST_CHECK(context, column.geometry.has_value());
            TEST_CHECK(context, column.geometry->crs.authority == "EPSG");
            TEST_CHECK(context, column.geometry->crs.code == 21781);
        }
        TEST_CHECK_EQ(context, geometryColumns, 8u);

        const auto storageOf = [&](const char* property) {
            const auto mapping = std::get_if<GeometryMapping>(
                &relational.propertyMapping(PropertyMappingId(
                    std::string("GeomModel.Objects.Geo.") + property +
                    "@GeomModel.Objects.Geo")));
            return mapping->storageKind;
        };
        TEST_CHECK(context, storageOf("point") == StorageGeometryKind::Point);
        TEST_CHECK(context,
                   storageOf("point3") == StorageGeometryKind::Point);
        TEST_CHECK(context,
                   storageOf("straight") == StorageGeometryKind::LineString);
        TEST_CHECK(context,
                   storageOf("curved") ==
                       StorageGeometryKind::CompoundCurve);
        TEST_CHECK(context,
                   storageOf("surface") == StorageGeometryKind::Polygon);
        TEST_CHECK(context,
                   storageOf("curvedSurface") ==
                       StorageGeometryKind::CurvePolygon);
        TEST_CHECK(context,
                   storageOf("area") == StorageGeometryKind::Polygon);
        TEST_CHECK(context,
                   storageOf("multiSurface") ==
                       StorageGeometryKind::MultiPolygon);

        const auto dimensionOf = [&](const char* property) {
            const auto mapping = std::get_if<GeometryMapping>(
                &relational.propertyMapping(PropertyMappingId(
                    std::string("GeomModel.Objects.Geo.") + property +
                    "@GeomModel.Objects.Geo")));
            return mapping->dimension;
        };
        TEST_CHECK(context, dimensionOf("point") == 2);
        TEST_CHECK(context, dimensionOf("point3") == 3);

        const auto interlisKindOf = [&](const char* property) {
            const auto mapping = std::get_if<GeometryMapping>(
                &relational.propertyMapping(PropertyMappingId(
                    std::string("GeomModel.Objects.Geo.") + property +
                    "@GeomModel.Objects.Geo")));
            return mapping->interlisKind;
        };
        TEST_CHECK(context,
                   interlisKindOf("area") == model::GeometryKind::Area);
        TEST_CHECK(context,
                   interlisKindOf("curvedSurface") ==
                       model::GeometryKind::Surface);

        // arcs are preserved: PreserveCurves, no tolerance
        const auto curved = std::get_if<GeometryMapping>(
            &relational.propertyMapping(PropertyMappingId(
                "GeomModel.Objects.Geo.curved@GeomModel.Objects.Geo")));
        TEST_CHECK(context, curved->arcStorage == ArcStorage::PreserveCurves);
        TEST_CHECK(context, !curved->arcTolerance.has_value());
    }

    // -- GeoPackage: one primary geometry column, further geometries in
    //    secondary tables -------------------------------------------------
    {
        const RelationalModel relational =
            plan(kTwoGeometries, "TwoGeomModel.ili",
                 geoPackageCapabilities());
        TEST_CHECK_EQ(context, relational.tables().size(), 2u);
        const TableMapping& main = relational.tables()[0];
        TEST_CHECK_EQ(context, main.sqlName, std::string("geo"));
        std::size_t mainGeometryColumns = 0;
        for (const ColumnMapping& column : main.columns) {
            if (column.logicalKind == LogicalColumnKind::Geometry) {
                ++mainGeometryColumns;
            }
        }
        TEST_CHECK_EQ(context, mainGeometryColumns, 1u);

        const TableMapping& secondary = relational.tables()[1];
        TEST_CHECK(context, secondary.kind == TableKind::SecondaryGeometry);
        TEST_CHECK(context,
                   secondary.mainTable &&
                       secondary.mainTable->value ==
                           "TwoGeomModel.Objects.Geo");
        TEST_CHECK(context, !secondary.foreignKeys.empty());
        TEST_CHECK(context,
                   secondary.foreignKeys[0].targetTable.value ==
                       "TwoGeomModel.Objects.Geo");
    }

    // -- PostgreSQL: two geometry columns in the main table ----------------
    {
        const RelationalModel relational =
            plan(kTwoGeometries, "TwoGeomModel.ili", postgresCapabilities());
        TEST_CHECK_EQ(context, relational.tables().size(), 1u);
        const TableMapping& main = relational.tables()[0];
        std::size_t geometryColumns = 0;
        for (const ColumnMapping& column : main.columns) {
            if (column.logicalKind == LogicalColumnKind::Geometry) {
                ++geometryColumns;
            }
        }
        TEST_CHECK_EQ(context, geometryColumns, 2u);
    }

    // -- default-crs option as fallback ------------------------------------
    {
        MappingOptions options;
        options.defaultCrs = CrsBinding{"EPSG", 4326, std::nullopt};
        const RelationalModel relational =
            plan(kNoCrsModel, "NoCrsModel.ili", postgresCapabilities(),
                 options);
        const auto mapping = std::get_if<GeometryMapping>(
            &relational.propertyMapping(PropertyMappingId(
                "NoCrsModel.Objects.Geo.point@NoCrsModel.Objects.Geo")));
        TEST_CHECK(context, mapping != nullptr);
        if (mapping != nullptr) {
            TEST_CHECK(context, mapping->crs.code == 4326);
        }
    }

    // -- no CRS anywhere -> fail closed ------------------------------------
    {
        ili2db::test::CompiledModel compiled("NoCrsModel.ili", kNoCrsModel);
        TEST_CHECK(context, compiled.success());
        MappingPlanner planner(compiled.modelView(), MappingOptions{},
                               postgresCapabilities());
        bool threw = false;
        try {
            (void)planner.plan();
        } catch (const ili2db::Ili2dbError& error) {
            threw = error.code() == ili2db::ErrorCode::UnsupportedFeature;
            TEST_CHECK(context,
                       std::string(error.what()).find("EPSG") !=
                           std::string::npos);
        }
        TEST_CHECK(context, threw);
    }

    // -- determinism: 20 plans byte-identical ------------------------------
    {
        ili2db::test::CompiledModel compiled("GeomModel.ili", kGeometryModel);
        TEST_CHECK(context, compiled.success());
        std::string reference;
        for (int i = 0; i < 20; ++i) {
            MappingPlanner planner(compiled.modelView(), MappingOptions{},
                                   postgresCapabilities());
            const std::string json = planner.plan().canonicalJson();
            if (i == 0) {
                reference = json;
            } else {
                TEST_CHECK(context, json == reference);
            }
        }
    }

    return ili2db::test::exitCode(context);
}
