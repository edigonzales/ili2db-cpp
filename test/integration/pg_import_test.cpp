// Phase 6 integration test (sub-step 1): create a flat PostgreSQL schema
// and import a small XTF through the local transfer pipeline; verify rows,
// dataset/basket metadata and rollback on error. Runs on the host against
// the pinned Docker-PostGIS instance (12-local-cli-and-docker-development.md
// §5.2).

#include "TestFramework.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/geometry/Wkb.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/model/ModelView.h"
#include "ili2db/postgres/PgConnection.h"
#include "ili2db/postgres/PgIdGenerator.h"
#include "ili2db/postgres/PgImportMetadataWriter.h"
#include "ili2db/postgres/PostgresDialect.h"
#include "ili2db/postgres/PostgisGeometryBinder.h"
#include "ili2db/postgres/PostgisSupport.h"
#include "ili2db/schema/SchemaLowerer.h"
#include "ili2db/transfer/EventImporter.h"
#include "ili2db/transfer/ImportSession.h"

#include "ilic/ModelCompilation.h"
#include "iox/ByteView.h"
#include "iox/ilic/IlicModelIndex.h"

#include <cstdint>
#include <cstdlib>
#include <optional>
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
using ili2db::transfer::ImportState;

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
<ili:model xmlns="http://www.interlis.ch/models/FlatImp">FlatImp</ili:model>
</ili:models>
</ili:headersection>
<ili:datasection>
<Objects xmlns="http://www.interlis.ch/models/FlatImp" ili:bid="b1">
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
<Identified xmlns="http://www.interlis.ch/models/FlatImp" ili:bid="b1">
<Ident ili:tid="550E8400-E29B-41D4-A716-446655440000"><name>ident-a</name></Ident>
</Identified>
<Inh xmlns="http://www.interlis.ch/models/FlatImp" ili:bid="b1">
<SubA ili:tid="a1"><baseAttr>shared-a</baseAttr><aAttr>aa</aAttr></SubA>
<SubB ili:tid="b1x"><baseAttr>shared-b</baseAttr><bAttr>bb</bAttr></SubB>
</Inh>
</ili:datasection>
</ili:transfer>
)xtf";

// XTF with a duplicate TID: the second object fails in the session after
// the first one was already inserted; the whole transfer must roll back
// (04 §27, duplicate TID is a transfer error per 08 §G.44).
const char* kBadXtf = R"xtf(<?xml version="1.0" encoding="UTF-8"?>
<ili:transfer xmlns:ili="http://www.interlis.ch/xtf/2.4/INTERLIS">
<ili:headersection sender="ili2db-cpp-test" version="2.4">
<ili:models>
<ili:model xmlns="http://www.interlis.ch/models/FlatImp">FlatImp</ili:model>
</ili:models>
</ili:headersection>
<ili:datasection>
<Objects xmlns="http://www.interlis.ch/models/FlatImp" ili:bid="b2">
<Sample ili:tid="dup"><flag>true</flag><count>1</count><label>first</label></Sample>
<Sample ili:tid="dup"><flag>false</flag><count>2</count><label>second</label></Sample>
</Objects>
</ili:datasection>
</ili:transfer>
)xtf";

std::string env(const char* name, const char* fallback) {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0' ? std::string(value)
                                                : std::string(fallback);
}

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

/// Drives one import through the given session; throws on reader
/// diagnostics of severity error.
void runImport(iox::Reader& reader, ImportSession& session) {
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
    for (const iox::Diagnostic& diagnostic : reader.takeDiagnostics()) {
        if (diagnostic.severity == iox::DiagnosticSeverity::Error) {
            throw ili2db::Ili2dbError(ili2db::ErrorCode::TransferError,
                                      "reader error: " + diagnostic.message);
        }
    }
}

} // namespace

int main() {
    ili2db::test::TestContext context;

    const std::string host = env("ILI2DB_PG_HOST", "localhost");
    const std::string port = env("ILI2DB_PG_PORT", "55432");
    const std::string database = env("ILI2DB_PG_DATABASE", "ili2db_test");
    const std::string user = env("ILI2DB_PG_USER", "ili2db");
    const std::string password = env("ILI2DB_PG_PASSWORD", "ili2db");
    const std::string schema = "ili2db_imp_" + port;

    // Compile once; the store must outlive all readers.
    ilic::ModelCompilationInput input;
    input.sources.push_back({"FlatImp.ili", kModel, 0});
    input.request.roots.push_back("FlatImp.ili");
    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        std::fprintf(stderr, "model compilation failed\n");
        return 1;
    }
    const ili2db::model::ModelView view(compilation.models());
    MappingOptions options;
    options.defaultCrs = ili2db::mapping::CrsBinding{"EPSG", 21781, {}};
    MappingPlanner planner(view, options,
                           ili2db::mapping::postgresCapabilities());
    const MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(planner.plan());
    const ili2db::schema::Schema lowered =
        SchemaLowerer(Backend::Postgres).lower(catalog.relationalModel());

    ili2db::postgres::PgConnectionOptions connectionOptions;
    connectionOptions.host = host;
    connectionOptions.port = static_cast<std::uint16_t>(std::atoi(port.c_str()));
    connectionOptions.database = database;
    connectionOptions.user = user;
    connectionOptions.password = password;
    ili2db::postgres::PgConnection connection =
        ili2db::postgres::PgConnection::connect(connectionOptions);
    const ili2db::postgres::PostgresDialect dialect;
    const auto qualified = [&](const char* table) {
        return dialect.quoteIdentifier(schema) + "." +
               dialect.quoteIdentifier(table);
    };

    try {
        connection.execute("DROP SCHEMA IF EXISTS " +
                           dialect.quoteIdentifier(schema) + " CASCADE");
    } catch (const ili2db::Ili2dbError&) {
    }

    // 1. Create the schema.
    {
        std::unique_ptr<ili2db::db::Transaction> transaction =
            connection.beginTransaction();
        connection.execute("CREATE SCHEMA " +
                           dialect.quoteIdentifier(schema));
        connection.execute("SET search_path TO " +
                           dialect.quoteIdentifier(schema) + ", public");
        ili2db::postgres::ensurePostgis(connection);
        for (const ili2db::schema::SqlStatement& statement :
             dialect.renderCreate(lowered)) {
            connection.execute(statement.sql);
        }
        transaction->commit();
    }

    // 2. Import the valid transfer through the strict model-aware reader.
    {
        iox::ilic::IlicXtfReaderOptions readerOptions;
        readerOptions.xtf.sourceName = "test.xtf";
        readerOptions.rejectUnknownTopics = true;
        readerOptions.rejectUnknownClasses = true;
        // Properties are handled leniently: embedded association
        // attributes are not model properties for the pinned reader
        // baseline; the row encoders fail closed on anything the mapping
        // does not cover.
        readerOptions.rejectUnknownProperties = false;
        iox::ilic::IlicXtfReader reader(compilation.models(), readerOptions);
        reader.feed(iox::ByteView(kXtf));

        ImportOptions importOptions;
        importOptions.datasetName = "integration-dataset";
        ili2db::postgres::PgIdGenerator idGenerator(connection);
        ili2db::postgres::PgImportMetadataWriter metadataWriter(schema);
        ili2db::postgres::PostgisGeometryBinder geometryBinder;
        ImportSession session(connection, dialect, catalog, idGenerator,
                              geometryBinder, metadataWriter,
                              importOptions);
        runImport(reader, session);

        TEST_CHECK(context, session.state() == ImportState::Finished);
        TEST_CHECK_EQ(context, session.report().objects, 11U);
        TEST_CHECK_EQ(context, session.report().baskets, 3U);
        // The forward reference r1 -> t2 is resolved at transfer end.
        TEST_CHECK(context, session.report().deferredReferences >= 1U);

        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("sample")),
                      static_cast<std::int64_t>(2));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT acount FROM " + qualified("sample") +
                                      " WHERE label = 'hello'"),
                      static_cast<std::int64_t>(42));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("t_ili2db_basket")),
                      static_cast<std::int64_t>(3));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("t_ili2db_dataset")),
                      static_cast<std::int64_t>(1));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("t_ili2db_basket") +
                                      " WHERE topic = 'FlatImp.Objects'"),
                      static_cast<std::int64_t>(1));

        // UUIDOID: t_ili_tid stores the normalized lower-case uuid.
        {
            auto cursor = connection.query(
                "SELECT t_ili_tid FROM " + qualified("ident"), {});
            TEST_CHECK(context, cursor->next());
            const ili2db::db::DbValue value = cursor->value(0);
            const auto* uuid = std::get_if<ili2db::db::Uuid>(&value);
            TEST_CHECK(context, uuid != nullptr);
            if (uuid != nullptr) {
                TEST_CHECK_EQ(context, uuid->text,
                              std::string(
                                  "550e8400-e29b-41d4-a716-446655440000"));
            }
        }

        // smart2 inheritance: each concrete subclass has its own table
        // with the copied inherited attributes (03 §5).
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("suba")),
                      static_cast<std::int64_t>(1));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("suba") +
                                      " WHERE baseattr = 'shared-a' "
                                      "AND aattr = 'aa'"),
                      static_cast<std::int64_t>(1));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("subb") +
                                      " WHERE baseattr = 'shared-b' "
                                      "AND battr = 'bb'"),
                      static_cast<std::int64_t>(1));

        // Structure: one address row with parent link to the holder row.
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("address") +
                                      " WHERE street = 'Main Street' "
                                      "AND anumber = 42"),
                      static_cast<std::int64_t>(1));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("address") +
                                      " WHERE holder_address IS NOT NULL"),
                      static_cast<std::int64_t>(1));

        // Primitive collection: three tag rows, LIST positions 0..2.
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("holder_tags")),
                      static_cast<std::int64_t>(3));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("holder_tags") +
                                      " WHERE tags = 'green' AND t_seq = 1"),
                      static_cast<std::int64_t>(1));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("holder_tags") +
                                      " WHERE tags = 'blue' AND t_seq = 2"),
                      static_cast<std::int64_t>(1));

        // Internal references: the column holds the target's SQL id
        // (verified via a join on the referenced label).
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("refholder") +
                                      " r JOIN " + qualified("target") +
                                      " t ON r.target = t.t_id "
                                      "WHERE t.label = 'one'"),
                      static_cast<std::int64_t>(1));
        // Reference collection with a forward reference (t2 arrives
        // after the holder): both rows resolved.
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("refholder_targets") +
                                      " rt JOIN " + qualified("target") +
                                      " t ON rt.targets = t.t_id"),
                      static_cast<std::int64_t>(2));

        // Embedded association with attributes: own table with the
        // container role bound to the holder row and the other role
        // resolved from the REF payload.
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("emb") +
                                      " e JOIN " + qualified("c1") +
                                      " c ON e.item = c.t_id "
                                      "WHERE e.weight = 4.0"),
                      static_cast<std::int64_t>(1));
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("emb") +
                                      " e JOIN " + qualified("holder") +
                                      " h ON e.container = h.t_id "
                                      "WHERE h.aname = 'holder-a'"),
                      static_cast<std::int64_t>(1));

        // Lightweight embedded association: reference column on the
        // container (c1) resolves the holder TID.
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("c1") +
                                      " c JOIN " + qualified("holder") +
                                      " h ON c.afrom = h.t_id "
                                      "WHERE h.aname = 'holder-a'"),
                      static_cast<std::int64_t>(1));

        // Geometry: ST_AsEWKB roundtrip through the local decoder; the
        // arc control point must survive losslessly (03 §13.2).
        {
            auto cursor = connection.query(
                "SELECT ST_AsEWKB(arcLine) FROM " + qualified("geo"),
                {});
            TEST_CHECK(context, cursor->next());
            const ili2db::db::DbValue value = cursor->value(0);
            const auto* bytes =
                std::get_if<ili2db::Bytes>(&value);
            TEST_CHECK(context, bytes != nullptr);
            if (bytes != nullptr) {
                const ili2db::geometry::WkbToIomDecoder decoder;
                const iox::IomObject polyline = decoder.decode(*bytes);
                TEST_CHECK_EQ(context, polyline.tag().interlisName(),
                              std::string("POLYLINE"));
                const auto sequence =
                    polyline.object("sequence", 0);
                TEST_CHECK(context, sequence.has_value());
                if (sequence.has_value()) {
                    // Segment 1 of 2 is the ARC with the original
                    // control point.
                    const auto arc = sequence->object("segment", 1);
                    TEST_CHECK(context, arc.has_value());
                    if (arc.has_value()) {
                        TEST_CHECK_EQ(context,
                                      std::string(
                                          arc->primitive("A1")
                                              .value_or("")),
                                      std::string("2600050"));
                        TEST_CHECK_EQ(context,
                                      std::string(
                                          arc->primitive("A2")
                                              .value_or("")),
                                      std::string("1200000"));
                    }
                }
            }
        }

        // Geometry metadata: the arc line column is a COMPOUNDCURVE
        // with the mapped SRID.
        {
            auto cursor = connection.query(
                "SELECT type, srid FROM geometry_columns WHERE "
                "f_table_schema = $1 AND f_table_name = 'geo' "
                "AND f_geometry_column = 'arcline'",
                {ili2db::db::DbValue{schema}});
            TEST_CHECK(context, cursor->next());
            const std::string type =
                std::get<std::string>(cursor->value(0));
            std::int64_t srid = -1;
            const ili2db::db::DbValue sridValue = cursor->value(1);
            if (const auto* value =
                    std::get_if<std::int64_t>(&sridValue)) {
                srid = *value;
            } else if (const auto* value =
                           std::get_if<std::int32_t>(&sridValue)) {
                srid = *value;
            }
            TEST_CHECK_EQ(context, type, std::string("COMPOUNDCURVE"));
            TEST_CHECK_EQ(context, srid, static_cast<std::int64_t>(21781));
        }
    }

    // 3. Duplicate TID fails mid-transfer: everything (including the
    //    already-inserted first object) must roll back (04 §27).
    {
        iox::ilic::IlicXtfReaderOptions readerOptions;
        readerOptions.xtf.sourceName = "bad.xtf";
        iox::ilic::IlicXtfReader reader(compilation.models(), readerOptions);
        reader.feed(iox::ByteView(kBadXtf));

        ImportOptions importOptions;
        importOptions.datasetName = "integration-dataset";
        ili2db::postgres::PgIdGenerator idGenerator(connection);
        ili2db::postgres::PgImportMetadataWriter metadataWriter(schema);
        ili2db::postgres::PostgisGeometryBinder geometryBinder;
        ImportSession session(connection, dialect, catalog, idGenerator,
                              geometryBinder, metadataWriter,
                              importOptions);
        bool threw = false;
        try {
            runImport(reader, session);
        } catch (const ili2db::Ili2dbError&) {
            threw = true;
            // Explicit error path (as in the CLI): roll back immediately;
            // the destructor would roll back at scope end.
            session.rollback();
        }
        TEST_CHECK(context, threw);
        // The whole failed import (including the valid first object)
        // rolled back: still exactly the 2 rows of the good import.
        TEST_CHECK_EQ(context,
                      scalarQuery(connection,
                                  "SELECT count(*) FROM " +
                                      qualified("sample")),
                      static_cast<std::int64_t>(2));
    }

    // Cleanup.
    connection.execute("DROP SCHEMA IF EXISTS " +
                       dialect.quoteIdentifier(schema) + " CASCADE");

    return ili2db::test::exitCode(context);
}
