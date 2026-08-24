// Phase 6 integration test (sub-step 1): create a flat PostgreSQL schema
// and import a small XTF through the local transfer pipeline; verify rows,
// dataset/basket metadata and rollback on error. Runs on the host against
// the pinned Docker-PostGIS instance (12-local-cli-and-docker-development.md
// §5.2).

#include "TestFramework.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/model/ModelView.h"
#include "ili2db/postgres/PgConnection.h"
#include "ili2db/postgres/PgIdGenerator.h"
#include "ili2db/postgres/PgImportMetadataWriter.h"
#include "ili2db/postgres/PostgresDialect.h"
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
INTERLIS 2.3;

MODEL FlatImp (en)
  AT "mailto:ili2db-cpp@example.invalid" VERSION "2026-08-23" =

  TOPIC Objects =
    CLASS Sample =
      flag : BOOLEAN;
      count : 0 .. 2147483647;
      label : TEXT*40;
    END Sample;
  END Objects;

  TOPIC Identified =
    OID AS INTERLIS.UUIDOID;
    CLASS Ident =
      name : TEXT*20;
    END Ident;
  END Identified;

END FlatImp.
)ili";

const char* kXtf = R"xtf(<?xml version="1.0" encoding="UTF-8"?>
<TRANSFER xmlns="http://www.interlis.ch/INTERLIS2.3">
<HEADERSECTION SENDER="ili2db-cpp-test" VERSION="2.3">
<MODELS>
<MODEL NAME="FlatImp" VERSION="2026-08-23" URI="FlatImp.ili"/>
</MODELS>
</HEADERSECTION>
<DATASECTION>
<FlatImp.Objects BID="b1">
<FlatImp.Objects.Sample TID="s1"><flag>true</flag><count>42</count><label>hello</label></FlatImp.Objects.Sample>
<FlatImp.Objects.Sample TID="s2"><flag>false</flag><count>7</count><label>world</label></FlatImp.Objects.Sample>
</FlatImp.Objects>
<FlatImp.Identified BID="b1">
<FlatImp.Identified.Ident TID="550E8400-E29B-41D4-A716-446655440000"><name>ident-a</name></FlatImp.Identified.Ident>
</FlatImp.Identified>
</DATASECTION>
</TRANSFER>
)xtf";

// XTF with a duplicate TID: the second object fails in the session after
// the first one was already inserted; the whole transfer must roll back
// (04 §27, duplicate TID is a transfer error per 08 §G.44).
const char* kBadXtf = R"xtf(<?xml version="1.0" encoding="UTF-8"?>
<TRANSFER xmlns="http://www.interlis.ch/INTERLIS2.3">
<HEADERSECTION SENDER="ili2db-cpp-test" VERSION="2.3">
<MODELS>
<MODEL NAME="FlatImp" VERSION="2026-08-23" URI="FlatImp.ili"/>
</MODELS>
</HEADERSECTION>
<DATASECTION>
<FlatImp.Objects BID="b2">
<FlatImp.Objects.Sample TID="dup"><flag>true</flag><count>1</count><label>first</label></FlatImp.Objects.Sample>
<FlatImp.Objects.Sample TID="dup"><flag>false</flag><count>2</count><label>second</label></FlatImp.Objects.Sample>
</FlatImp.Objects>
</DATASECTION>
</TRANSFER>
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
        readerOptions.rejectUnknownProperties = true;
        iox::ilic::IlicXtfReader reader(compilation.models(), readerOptions);
        reader.feed(iox::ByteView(kXtf));

        ImportOptions importOptions;
        importOptions.datasetName = "integration-dataset";
        ili2db::postgres::PgIdGenerator idGenerator(connection);
        ili2db::postgres::PgImportMetadataWriter metadataWriter(schema);
        ImportSession session(connection, dialect, catalog, idGenerator,
                              metadataWriter, importOptions);
        runImport(reader, session);

        TEST_CHECK(context, session.state() == ImportState::Finished);
        TEST_CHECK_EQ(context, session.report().objects, 3U);
        TEST_CHECK_EQ(context, session.report().baskets, 2U);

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
                      static_cast<std::int64_t>(2));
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
        ImportSession session(connection, dialect, catalog, idGenerator,
                              metadataWriter, importOptions);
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
