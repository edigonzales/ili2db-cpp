// Phase 8 integration test: GeoPackage create-schema + import through the
// local transfer pipeline, container metadata verification and the
// lossless arc roundtrip through the GeoPackageBinary codec. No Docker
// needed: GeoPackage is a file format (12 §5.1).

#include "TestFramework.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/geometry/Wkb.h"
#include "ili2db/gpkg/GeoPackageCatalogWriter.h"
#include "ili2db/gpkg/GeoPackageDialect.h"
#include "ili2db/gpkg/GeoPackageGeometryCodec.h"
#include "ili2db/gpkg/GeoPackageInitializer.h"
#include "ili2db/gpkg/GpkgGeometryBinder.h"
#include "ili2db/gpkg/GpkgIdGenerator.h"
#include "ili2db/gpkg/GpkgImportMetadataWriter.h"
#include "ili2db/gpkg/SqliteConnection.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/metadata/MetadataRepository.h"
#include "ili2db/model/ModelView.h"
#include "ili2db/schema/SchemaLowerer.h"
#include "ili2db/transfer/EventImporter.h"
#include "ili2db/transfer/ImportSession.h"

#include "ilic/ModelCompilation.h"
#include "iox/ByteView.h"
#include "iox/ilic/IlicModelIndex.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace {

using ili2db::mapping::MappingCatalog;
using ili2db::mapping::MappingOptions;
using ili2db::mapping::MappingPlanner;
using ili2db::schema::Backend;
using ili2db::schema::SchemaLowerer;
using ili2db::transfer::EventImporter;
using ili2db::transfer::ImportOptions;
using ili2db::transfer::ImportSession;

const char* kModel = R"ili(
INTERLIS 2.4;

MODEL GpkgImp (en)
  AT "mailto:ili2db-cpp@example.invalid" VERSION "2026-08-23" =

  DOMAIN
    Coord2 = COORD
      2460000.000 .. 2870000.000 [m],
      1045000.000 .. 1310000.000 [m];

  TOPIC Objects =
    OID AS INTERLIS.STANDARDOID;

    CLASS Sample =
      flag : BOOLEAN;
      count : 0 .. 2147483647;
      label : TEXT*40;
    END Sample;

    STRUCTURE Address =
      street : TEXT*40;
      number : 0 .. 9999;
    END Address;

    CLASS Holder =
      name : TEXT*20;
      address : Address;
      tags : LIST {0..*} OF TEXT*20;
    END Holder;

    CLASS Target =
      label : TEXT*20;
    END Target;

    CLASS RefHolder =
      name : TEXT*20;
      target : REFERENCE TO Target;
    END RefHolder;

    CLASS Geo =
      point : Coord2;
      arcLine : POLYLINE WITH (STRAIGHTS, ARCS) VERTEX Coord2;
    END Geo;

    CLASS C1 =
      cattr : TEXT*10;
    END C1;

    ASSOCIATION Emb =
      container -- {1} Holder;
      item -- {0..*} C1;
      weight : 0.0 .. 100.0;
    END Emb;
  END Objects;

END GpkgImp.
)ili";

const char* kXtf = R"xtf(<?xml version="1.0" encoding="UTF-8"?>
<ili:transfer xmlns:ili="http://www.interlis.ch/xtf/2.4/INTERLIS" xmlns:geom="http://www.interlis.ch/geometry/1.0">
<ili:headersection sender="ili2db-cpp-test" version="2.4">
<ili:models>
<ili:model xmlns="http://www.interlis.ch/xtf/2.4/GpkgImp">GpkgImp</ili:model>
</ili:models>
</ili:headersection>
<ili:datasection>
<Objects xmlns="http://www.interlis.ch/xtf/2.4/GpkgImp" ili:bid="b1">
<Sample ili:tid="s1"><flag>true</flag><count>42</count><label>hello</label></Sample>
<Sample ili:tid="s2"><flag>false</flag><count>7</count><label>world</label></Sample>
<Holder ili:tid="h1">
<name>holder-a</name>
<address><Address><street>Main Street</street><number>42</number></Address></address>
<tags>red</tags><tags>green</tags><tags>blue</tags>
</Holder>
<RefHolder ili:tid="r1">
<name>ref-holder</name>
<target ili:ref="t1"/>
</RefHolder>
<Target ili:tid="t1"><label>one</label></Target>
<Geo ili:tid="g1">
<point><geom:coord><geom:c1>2600000.0</geom:c1><geom:c2>1200000.0</geom:c2></geom:coord></point>
<arcLine><geom:polyline><geom:coord><geom:c1>2600000.0</geom:c1><geom:c2>1200000.0</geom:c2></geom:coord><geom:arc><geom:a1>2600050.0</geom:a1><geom:a2>1200000.0</geom:a2><geom:c1>2600100.0</geom:c1><geom:c2>1200100.0</geom:c2></geom:arc><geom:coord><geom:c1>2600200.0</geom:c1><geom:c2>1200100.0</geom:c2></geom:coord></geom:polyline></arcLine>
</Geo>
<C1 ili:tid="c1">
<cattr>cc</cattr>
<Emb ili:ref="h1"><weight>04.0</weight></Emb>
</C1>
</Objects>
</ili:datasection>
</ili:transfer>
)xtf";

std::int64_t scalarQuery(ili2db::db::Connection& connection,
                         const std::string& sql) {
    auto cursor = connection.query(sql, {});
    if (!cursor->next() || cursor->isNull(0)) {
        return -1;
    }
    const ili2db::db::DbValue value = cursor->value(0);
    if (const auto* id = std::get_if<std::int64_t>(&value)) {
        return *id;
    }
    return -1;
}

bool booleanQuery(ili2db::db::Connection& connection,
                  const std::string& sql) {
    auto cursor = connection.query(sql, {});
    if (!cursor->next() || cursor->isNull(0)) {
        return false;
    }
    const ili2db::db::DbValue value = cursor->value(0);
    if (const auto* flag = std::get_if<bool>(&value)) {
        return *flag;
    }
    if (const auto* flag = std::get_if<std::int64_t>(&value)) {
        return *flag != 0;
    }
    return false;
}

} // namespace

int main() {
    ili2db::test::TestContext context;

    const std::string path =
        "/tmp/ili2db_gpkg_test_" + std::to_string(getpid()) + ".gpkg";
    std::remove(path.c_str());

    // 1. Compile + plan + lower.
    ilic::ModelCompilationInput input;
    input.sources.push_back({"GpkgImp.ili", kModel, 0});
    input.request.roots.push_back("GpkgImp.ili");
    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        std::fprintf(stderr, "model compilation failed\n");
        return 1;
    }
    const ili2db::model::ModelView view(compilation.models());
    MappingOptions options;
    options.defaultCrs = ili2db::mapping::CrsBinding{"EPSG", 21781, {}};
    MappingPlanner planner(view, options,
                           ili2db::mapping::geoPackageCapabilities());
    const MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(planner.plan());
    const ili2db::schema::Schema schema =
        SchemaLowerer(Backend::GeoPackage)
            .lower(catalog.relationalModel());

    // 2. Create the GeoPackage.
    ili2db::gpkg::SqliteOptions sqliteOptions;
    sqliteOptions.path = path;
    ili2db::gpkg::SqliteConnection connection =
        ili2db::gpkg::SqliteConnection::open(sqliteOptions);
    const ili2db::gpkg::GeoPackageInitializer initializer;
    const ili2db::gpkg::GeoPackageDialect dialect;
    {
        std::unique_ptr<ili2db::db::Transaction> transaction =
            connection.beginTransaction();
        initializer.initialize(connection);
        connection.execute("PRAGMA foreign_keys = ON");
        for (const ili2db::schema::SqlStatement& statement :
             dialect.renderCreate(schema)) {
            connection.execute(statement.sql);
        }
        const ili2db::gpkg::GeoPackageCatalogWriter catalogWriter;
        for (const ili2db::schema::Table& table : schema.tables) {
            if (table.name.name().rfind("t_ili2db_", 0) == 0 ||
                !table.mappingId.has_value()) {
                continue;
            }
            bool hasGeometry = false;
            std::optional<int> srsId;
            for (const ili2db::schema::Column& column : table.columns) {
                const auto* geometry = std::get_if<
                    ili2db::schema::GeometryType>(&column.type);
                if (geometry != nullptr) {
                    hasGeometry = true;
                    if (!srsId.has_value()) {
                        srsId = geometry->srid;
                    }
                }
            }
            catalogWriter.registerTable(
                connection, table.name.name(),
                hasGeometry ? "features" : "attributes",
                table.name.name(), srsId.value_or(0));
            for (const ili2db::schema::Column& column : table.columns) {
                const auto* geometry = std::get_if<
                    ili2db::schema::GeometryType>(&column.type);
                if (geometry == nullptr) {
                    continue;
                }
                std::string typeName =
                    ili2db::schema::geometryKindName(geometry->kind);
                for (char& character : typeName) {
                    character = static_cast<char>(
                        std::toupper(static_cast<unsigned char>(character)));
                }
                catalogWriter.registerGeometry(
                    connection, table.name.name(), column.name.name(),
                    typeName, geometry->srid, geometry->dimension);
            }
        }
        const ili2db::metadata::MetadataRepository repository(
            ili2db::metadata::MetadataDialect::GeoPackage, "");
        std::vector<ili2db::metadata::StoredModelSource> modelSources;
        for (const ilic::CompiledModel& compiled :
             compilation.result().models) {
            if (compiled.uri == "INTERLIS" || compiled.uri.empty()) {
                continue;
            }
            modelSources.push_back(
                {compiled.uri, compiled.name, compiled.iliVersion, kModel});
        }
        repository.writeMapping(connection, catalog, modelSources);
        transaction->commit();
    }

    // 3. Container metadata (05 §6.2/§6.5).
    TEST_CHECK_EQ(context,
                  scalarQuery(connection, "PRAGMA application_id"),
                  static_cast<std::int64_t>(
                      ili2db::gpkg::GeoPackageInitializer::kApplicationId));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection, "PRAGMA user_version"),
                  static_cast<std::int64_t>(
                      ili2db::gpkg::GeoPackageInitializer::kUserVersion));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM gpkg_contents WHERE "
                              "data_type = 'features'"),
                  static_cast<std::int64_t>(2));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM gpkg_geometry_columns "
                              "WHERE table_name = 'geo'"),
                  static_cast<std::int64_t>(1));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM gpkg_geometry_columns "
                              "WHERE table_name = 'geo_arcline'"),
                  static_cast<std::int64_t>(1));

    // 4. Import.
    {
        iox::ilic::IlicXtfReaderOptions readerOptions;
        readerOptions.xtf.sourceName = "test.xtf";
        readerOptions.rejectUnknownTopics = true;
        readerOptions.rejectUnknownClasses = true;
        readerOptions.rejectUnknownProperties = false;
        iox::ilic::IlicXtfReader reader(compilation.models(),
                                        readerOptions);
        reader.feed(iox::ByteView(kXtf));

        ImportOptions importOptions;
        importOptions.datasetName = "gpkg-dataset";
        ili2db::gpkg::GpkgIdGenerator idGenerator(connection, catalog);
        ili2db::gpkg::GpkgGeometryBinder geometryBinder;
        ili2db::gpkg::GpkgImportMetadataWriter metadataWriter;
        ImportSession session(connection, dialect, catalog, idGenerator,
                              geometryBinder, metadataWriter,
                              importOptions);
        EventImporter importer(session);
        while (!reader.isFinished()) {
            const iox::ReadOutcome outcome = reader.next();
            switch (outcome.progress) {
            case iox::ReaderProgress::Event:
                importer.accept(*outcome.event);
                break;
            case iox::ReaderProgress::NeedInput:
                reader.finish();
                break;
            case iox::ReaderProgress::End:
                break;
            }
        }
        TEST_CHECK(context, session.state() ==
                                ili2db::transfer::ImportState::Finished);
        TEST_CHECK_EQ(context, session.report().objects, 7U);
    }

    // 5. Row verification.
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM sample"),
                  static_cast<std::int64_t>(2));
    TEST_CHECK(context,
               booleanQuery(connection,
                            "SELECT acount = 42 FROM sample WHERE "
                            "label = 'hello'"));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM address WHERE street "
                              "= 'Main Street'"),
                  static_cast<std::int64_t>(1));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM holder_tags"),
                  static_cast<std::int64_t>(3));
    TEST_CHECK(context,
               booleanQuery(connection,
                            "SELECT r.target = (SELECT t_id FROM target "
                            "WHERE label = 'one') FROM refholder r"));

    // Embedded association with attributes: own table with the
    // container role bound to the holder row. The decimal attribute is
    // stored losslessly as text (ADR-0006).
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM emb "
                              "WHERE weight = '04.0'"),
                  static_cast<std::int64_t>(1));
    TEST_CHECK(context,
               booleanQuery(connection,
                            "SELECT e.container = (SELECT t_id FROM holder "
                            "WHERE aname = 'holder-a') FROM emb e"));

    // 6. Lossless arc roundtrip: GeoPackageBinary -> WKB -> IOM; the arc
    //    control point must survive exactly (03 §13.2).
    {
        auto cursor = connection.query(
            "SELECT arcline FROM geo_arcline", {});
        TEST_CHECK(context, cursor->next());
        const ili2db::db::DbValue value = cursor->value(0);
        const auto* blob = std::get_if<ili2db::Bytes>(&value);
        TEST_CHECK(context, blob != nullptr);
        if (blob != nullptr) {
            const ili2db::gpkg::GeoPackageGeometryCodec codec;
            const ili2db::gpkg::DecodedGeoPackageGeometry decoded =
                codec.decode(*blob);
            TEST_CHECK_EQ(context, decoded.srsId, 21781);
            const ili2db::geometry::WkbToIomDecoder decoder;
            const iox::IomObject polyline = decoder.decode(decoded.wkb);
            const auto sequence = polyline.object("sequence", 0);
            TEST_CHECK(context, sequence.has_value());
            if (sequence.has_value()) {
                const auto arc = sequence->object("segment", 1);
                TEST_CHECK(context, arc.has_value());
                if (arc.has_value()) {
                    TEST_CHECK_EQ(context,
                                  std::string(arc->primitive("A1")
                                                  .value_or("")),
                                  std::string("2600050"));
                    TEST_CHECK_EQ(context,
                                  std::string(arc->primitive("A2")
                                                  .value_or("")),
                                  std::string("1200000"));
                }
            }
        }
    }

    // 7. Metadata roundtrip: the persisted mapping metadata matches the
    //    planned catalog.
    {
        const ili2db::metadata::MetadataRepository repository(
            ili2db::metadata::MetadataDialect::GeoPackage, "");
        repository.verifyMapping(connection, catalog);
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM "
                                  "t_ili2db_classname"),
                      static_cast<std::int64_t>(
                          catalog.metadataPlan().classNames.size()));
    }

    connection = ili2db::gpkg::SqliteConnection::open(sqliteOptions);
    std::remove(path.c_str());
    return ili2db::test::exitCode(context);
}
