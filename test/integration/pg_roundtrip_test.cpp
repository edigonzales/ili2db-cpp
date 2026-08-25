// Phase 7 integration test (case A): C++ create + import + export +
// re-import, then semantic equality of both database states (04 §26).
// Runs on the host against the pinned Docker-PostGIS instance.

#include "TestFramework.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/metadata/MetadataRepository.h"
#include "ili2db/model/ModelView.h"
#include "ili2db/postgres/PgConnection.h"
#include "ili2db/postgres/PgIdGenerator.h"
#include "ili2db/postgres/PgImportMetadataWriter.h"
#include "ili2db/postgres/PostgresDialect.h"
#include "ili2db/postgres/PostgisGeometryBinder.h"
#include "ili2db/postgres/PostgisSupport.h"
#include "ili2db/schema/SchemaLowerer.h"
#include "ili2db/transfer/EventImporter.h"
#include "ili2db/transfer/ExportSession.h"
#include "ili2db/transfer/ImportSession.h"

#include "ilic/ModelCompilation.h"
#include "iox/ByteView.h"
#include "iox/ilic/IlicModelIndex.h"
#include "iox/Writer.h"

#include <cstdint>
#include <cstdlib>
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

MODEL FlatImp (en)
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
      targets : LIST {0..*} OF REFERENCE TO Target;
    END RefHolder;

    CLASS C1 =
      cattr : TEXT*10;
    END C1;

    ASSOCIATION Emb =
      container -- {1} Holder;
      item -- {0..*} C1;
      weight : 0.0 .. 100.0;
    END Emb;

    ASSOCIATION Lw =
      from -- {0..1} Holder;
      to -- {0..1} C1;
    END Lw;

    CLASS Geo =
      point : Coord2;
      line : POLYLINE WITH (STRAIGHTS) VERTEX Coord2;
      arcLine : POLYLINE WITH (STRAIGHTS, ARCS) VERTEX Coord2;
    END Geo;
  END Objects;

  TOPIC Identified =
    OID AS INTERLIS.UUIDOID;
    CLASS Ident =
      name : TEXT*20;
    END Ident;
  END Identified;

  TOPIC Inh =
    CLASS Base (ABSTRACT) =
      baseAttr : MANDATORY TEXT*20;
    END Base;
    CLASS SubA EXTENDS Base =
      aAttr : TEXT*10;
    END SubA;
    CLASS SubB EXTENDS Base =
      bAttr : TEXT*10;
    END SubB;
  END Inh;

END FlatImp.
)ili";

const char* kXtf = R"xtf(<?xml version="1.0" encoding="UTF-8"?>
<ili:transfer xmlns:ili="http://www.interlis.ch/xtf/2.4/INTERLIS" xmlns:geom="http://www.interlis.ch/geometry/1.0">
<ili:headersection sender="ili2db-cpp-test" version="2.4">
<ili:models>
<ili:model xmlns="http://www.interlis.ch/xtf/2.4/FlatImp">FlatImp</ili:model>
</ili:models>
</ili:headersection>
<ili:datasection>
<Objects xmlns="http://www.interlis.ch/xtf/2.4/FlatImp" ili:bid="b1">
<Sample ili:tid="s1"><flag>true</flag><count>42</count><label>hello</label></Sample>
<Sample ili:tid="s2"><flag>false</flag><count>7</count><label>world</label></Sample>
<Holder ili:tid="h1">
<name>holder-a</name>
<address><street>Main Street</street><number>42</number></address>
<tags>red</tags><tags>green</tags><tags>blue</tags>
</Holder>
<RefHolder ili:tid="r1">
<name>ref-holder</name>
<target ili:ref="t1"/>
<targets ili:ref="t1"/>
<targets ili:ref="t2"/>
</RefHolder>
<Target ili:tid="t1"><label>one</label></Target>
<Target ili:tid="t2"><label>two</label></Target>
<C1 ili:tid="c1">
<cattr>cc</cattr>
<Emb ili:ref="h1"><weight>04.0</weight></Emb>
<Lw ili:ref="h1"/>
</C1>
<Geo ili:tid="g1">
<point><geom:coord><geom:c1>2600000.0</geom:c1><geom:c2>1200000.0</geom:c2></geom:coord></point>
<line><geom:polyline><geom:coord><geom:c1>2600000.0</geom:c1><geom:c2>1200000.0</geom:c2></geom:coord><geom:coord><geom:c1>2600100.0</geom:c1><geom:c2>1200100.0</geom:c2></geom:coord></geom:polyline></line>
<arcLine><geom:polyline><geom:coord><geom:c1>2600000.0</geom:c1><geom:c2>1200000.0</geom:c2></geom:coord><geom:arc><geom:a1>2600050.0</geom:a1><geom:a2>1200000.0</geom:a2><geom:c1>2600100.0</geom:c1><geom:c2>1200100.0</geom:c2></geom:arc><geom:coord><geom:c1>2600200.0</geom:c1><geom:c2>1200100.0</geom:c2></geom:coord></geom:polyline></arcLine>
</Geo>
</Objects>
<Identified xmlns="http://www.interlis.ch/xtf/2.4/FlatImp" ili:bid="b1">
<Ident ili:tid="550E8400-E29B-41D4-A716-446655440000"><name>ident-a</name></Ident>
</Identified>
<Inh xmlns="http://www.interlis.ch/xtf/2.4/FlatImp" ili:bid="b1">
<SubA ili:tid="a1"><baseAttr>shared-a</baseAttr><aAttr>aa</aAttr></SubA>
<SubB ili:tid="b1x"><baseAttr>shared-b</baseAttr><bAttr>bb</bAttr></SubB>
</Inh>
</ili:datasection>
</ili:transfer>
)xtf";

std::string env(const char* name, const char* fallback) {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0' ? std::string(value)
                                                : std::string(fallback);
}

struct Pg final {
    std::string host;
    std::string port;
    std::string database;
    std::string user;
    std::string password;
};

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
    if (const auto* id = std::get_if<std::int32_t>(&value)) {
        return *id;
    }
    return -1;
}

bool booleanQuery(ili2db::db::Connection& connection,
                  const std::string& sql) {
    auto cursor = connection.query(sql, {});
    return cursor->next() && !cursor->isNull(0) &&
           std::get<bool>(cursor->value(0));
}

struct Setup final {
    explicit Setup(ilic::ModelCompilation compilation,
                   MappingCatalog catalog,
                   ili2db::schema::Schema lowered)
        : compilation(std::move(compilation)),
          catalog(std::move(catalog)),
          lowered(std::move(lowered)) {}

    ilic::ModelCompilation compilation;
    MappingCatalog catalog;
    ili2db::schema::Schema lowered;
};

Setup compileAndPlan() {
    ilic::ModelCompilationInput input;
    input.sources.push_back({"FlatImp.ili", kModel, 0});
    input.request.roots.push_back("FlatImp.ili");
    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        std::fprintf(stderr, "model compilation failed\n");
        std::exit(2);
    }
    const ili2db::model::ModelView view(compilation.models());
    MappingOptions options;
    options.defaultCrs = ili2db::mapping::CrsBinding{"EPSG", 21781, {}};
    MappingPlanner planner(view, options,
                           ili2db::mapping::postgresCapabilities());
    MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(planner.plan());
    ili2db::schema::Schema lowered =
        SchemaLowerer(Backend::Postgres).lower(catalog.relationalModel());
    return Setup{std::move(compilation), std::move(catalog),
                 std::move(lowered)};
}

ili2db::postgres::PgConnection connect(const Pg& pg) {
    ili2db::postgres::PgConnectionOptions options;
    options.host = pg.host;
    options.port = static_cast<std::uint16_t>(std::atoi(pg.port.c_str()));
    options.database = pg.database;
    options.user = pg.user;
    options.password = pg.password;
    return ili2db::postgres::PgConnection::connect(options);
}

void createSchema(ili2db::postgres::PgConnection& connection,
                  const ili2db::postgres::PostgresDialect& dialect,
                  const Setup& setup, const std::string& schema) {
    try {
        connection.execute("DROP SCHEMA IF EXISTS " +
                           dialect.quoteIdentifier(schema) + " CASCADE");
    } catch (const ili2db::Ili2dbError&) {
    }
    std::unique_ptr<ili2db::db::Transaction> transaction =
        connection.beginTransaction();
    connection.execute("CREATE SCHEMA " + dialect.quoteIdentifier(schema));
    connection.execute("SET search_path TO " +
                       dialect.quoteIdentifier(schema) + ", public");
    ili2db::postgres::ensurePostgis(connection);
    for (const ili2db::schema::SqlStatement& statement :
         dialect.renderCreate(setup.lowered)) {
        connection.execute(statement.sql);
    }
    transaction->commit();
}

void importXtf(ili2db::postgres::PgConnection& connection,
               const ili2db::postgres::PostgresDialect& dialect,
               const Setup& setup, const std::string& schema,
               const std::string& xtf) {
    iox::ilic::IlicXtfReaderOptions readerOptions;
    readerOptions.xtf.sourceName = "test.xtf";
    readerOptions.rejectUnknownTopics = true;
    readerOptions.rejectUnknownClasses = true;
    readerOptions.rejectUnknownProperties = false;
    iox::ilic::IlicXtfReader reader(setup.compilation.models(),
                                    readerOptions);
    reader.feed(iox::ByteView(xtf));

    ImportOptions options;
    options.datasetName = "roundtrip";
    ili2db::postgres::PgIdGenerator idGenerator(connection);
    ili2db::postgres::PgImportMetadataWriter metadataWriter(schema);
    ili2db::postgres::PostgisGeometryBinder geometryBinder;
    ImportSession session(connection, dialect, setup.catalog, idGenerator,
                          geometryBinder, metadataWriter, options);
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
    if (session.state() != ili2db::transfer::ImportState::Finished) {
        throw ili2db::Ili2dbError(
            ili2db::ErrorCode::TransferError,
            "roundtrip import did not finish");
    }
}

std::string exportXtf(ili2db::postgres::PgConnection& connection,
                      const ili2db::postgres::PostgresDialect& dialect,
                      const Setup& setup, const std::string& schema) {
    const ili2db::metadata::MetadataRepository repository(
        ili2db::metadata::MetadataDialect::PostgreSql, schema);
    const auto datasets = repository.readDatasets(connection);
    if (datasets.size() != 1) {
        throw ili2db::Ili2dbError(ili2db::ErrorCode::TransferError,
                                  "roundtrip expects exactly one dataset");
    }
    const auto baskets =
        repository.readBaskets(connection, datasets[0].sqlId);

    iox::ilic::IlicXtfWriterOptions writerOptions;
    writerOptions.xtf.version = iox::XtfVersion::V24;
    writerOptions.xtf.pretty = false;
    writerOptions.rejectUnknownProperties = false;
    std::shared_ptr<iox::StringOutputSink> sink =
        std::make_shared<iox::StringOutputSink>();
    iox::ilic::IlicXtfWriter writer(setup.compilation.models(), sink,
                                    writerOptions);

    ili2db::transfer::ExportOptions exportOptions;
    exportOptions.datasetName = datasets[0].name;
    exportOptions.xtfVersion = iox::XtfVersion::V24;
    ili2db::transfer::ExportSession session(
        connection, dialect, setup.catalog, exportOptions,
        ili2db::transfer::DatasetRow{datasets[0].sqlId, datasets[0].name},
        [&] {
            std::vector<ili2db::transfer::BasketRow> rows;
            for (const auto& basket : baskets) {
                rows.push_back(ili2db::transfer::BasketRow{
                    basket.sqlId, basket.basketId, basket.topic,
                    basket.datasetSqlId});
            }
            return rows;
        }());

    std::vector<iox::ModelEntry> modelEntries;
    for (const ilic::CompiledModel& model :
         setup.compilation.result().models) {
        if (model.name == "INTERLIS" || model.uri.empty()) {
            continue;
        }
        iox::ModelEntry entry{model.name, model.iliVersion, model.uri, {}};
        entry.xmlNamespace = iox::XmlQualifiedName(
            "http://www.interlis.ch/xtf/2.4/" + model.name, model.name);
        modelEntries.push_back(std::move(entry));
    }
    const ili2db::transfer::ExportReport report =
        session.run(writer, modelEntries);
    if (report.objects == 0) {
        throw ili2db::Ili2dbError(ili2db::ErrorCode::TransferError,
                                  "roundtrip export produced no objects");
    }
    return sink->takeString();
}

} // namespace

int main() {
    ili2db::test::TestContext context;

    const Pg pg{env("ILI2DB_PG_HOST", "localhost"),
                env("ILI2DB_PG_PORT", "55432"),
                env("ILI2DB_PG_DATABASE", "ili2db_test"),
                env("ILI2DB_PG_USER", "ili2db"),
                env("ILI2DB_PG_PASSWORD", "ili2db")};
    const std::string schemaA = "ili2db_rt_a_" + pg.port;
    const std::string schemaB = "ili2db_rt_b_" + pg.port;

    const Setup setup = compileAndPlan();
    ili2db::postgres::PgConnection connection = connect(pg);
    const ili2db::postgres::PostgresDialect dialect;
    const auto qualified = [&](const std::string& schema,
                               const char* table) {
        return dialect.quoteIdentifier(schema) + "." +
               dialect.quoteIdentifier(table);
    };

    // 1. Create A, import the fixture.
    createSchema(connection, dialect, setup, schemaA);
    importXtf(connection, dialect, setup, schemaA, kXtf);

    // 2. Export from A, import into B.
    const std::string exported = exportXtf(connection, dialect, setup,
                                           schemaA);
    createSchema(connection, dialect, setup, schemaB);
    importXtf(connection, dialect, setup, schemaB, exported);

    // 3. Semantic equality of both database states (04 §26).
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM " +
                                  qualified(schemaA, "sample")),
                  scalarQuery(connection,
                              "SELECT count(*) FROM " +
                                  qualified(schemaB, "sample")));
    TEST_CHECK(context,
               booleanQuery(
                   connection,
                   "SELECT bool_and(a.flag = b.flag AND a.acount = b.acount "
                   "AND a.label = b.label) FROM " +
                       qualified(schemaA, "sample") + " a JOIN " +
                       qualified(schemaB, "sample") +
                       " b USING (t_ili_tid)"));
    TEST_CHECK(context,
               booleanQuery(
                   connection,
                   "SELECT bool_and(a.apoint = b.apoint AND a.line = b.line "
                   "AND a.arcline = b.arcline) FROM " +
                       qualified(schemaA, "geo") + " a JOIN " +
                       qualified(schemaB, "geo") + " b USING (t_ili_tid)"));
    TEST_CHECK(context,
               booleanQuery(
                   connection,
                   "SELECT bool_and(a.aname = b.aname) FROM " +
                       qualified(schemaA, "holder") + " a JOIN " +
                       qualified(schemaB, "holder") +
                       " b USING (t_ili_tid)"));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM " +
                                  qualified(schemaB, "address")),
                  static_cast<std::int64_t>(1));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM " +
                                  qualified(schemaB, "holder_tags")),
                  static_cast<std::int64_t>(3));
    TEST_CHECK(context,
               booleanQuery(
                   connection,
                   "SELECT bool_and(a.weight = b.weight) FROM " +
                       qualified(schemaA, "emb") + " a, " +
                       qualified(schemaB, "emb") + " b"));
    TEST_CHECK(context,
               booleanQuery(
                   connection,
                   "SELECT bool_and(a.target = (SELECT t_id FROM " +
                       qualified(schemaA, "target") +
                       " WHERE label = 'one')) FROM " +
                       qualified(schemaA, "refholder") + " a"));
    TEST_CHECK(context,
               booleanQuery(
                   connection,
                   "SELECT bool_and(b.target = (SELECT t_id FROM " +
                       qualified(schemaB, "target") +
                       " WHERE label = 'one')) FROM " +
                       qualified(schemaB, "refholder") + " b"));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM " +
                                  qualified(schemaB, "refholder_targets")),
                  static_cast<std::int64_t>(2));
    TEST_CHECK_EQ(context,
                  scalarQuery(connection,
                              "SELECT count(*) FROM " +
                                  qualified(schemaB, "suba")),
                  static_cast<std::int64_t>(1));
    TEST_CHECK(context,
               booleanQuery(
                   connection,
                   "SELECT bool_and(a.t_ili_tid = b.t_ili_tid) FROM " +
                       qualified(schemaA, "ident") + " a JOIN " +
                       qualified(schemaB, "ident") +
                       " b USING (t_ili_tid)"));

    // Cleanup.
    connection.execute("DROP SCHEMA IF EXISTS " +
                       dialect.quoteIdentifier(schemaA) + " CASCADE");
    connection.execute("DROP SCHEMA IF EXISTS " +
                       dialect.quoteIdentifier(schemaB) + " CASCADE");

    return ili2db::test::exitCode(context);
}
