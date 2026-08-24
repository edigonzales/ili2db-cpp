// Phase 5 integration test: create a real PostgreSQL/PostGIS schema via the
// local ili2db-postgres backend against the pinned Docker-PostGIS instance,
// introspect it, and verify the persisted metadata (12-local-cli-and-docker-
// development.md §5.2). The test binary runs on the host; only the database
// runs in Docker.
//
// Prerequisites (else the wrapper script skips with exit 77):
//   - PostgreSQL/PostGIS reachable via ILI2DB_PG_* environment variables.

#include "TestFramework.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/metadata/MetadataRepository.h"
#include "ili2db/model/ModelView.h"
#include "ili2db/postgres/PgConnection.h"
#include "ili2db/postgres/PgSchemaInspector.h"
#include "ili2db/postgres/PostgresDialect.h"
#include "ili2db/postgres/PostgisSupport.h"
#include "ili2db/schema/SchemaLowerer.h"

#include "ilic/ModelCompilation.h"

#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace {

using ili2db::db::IntrospectedColumn;
using ili2db::db::IntrospectedTable;
using ili2db::mapping::MappingCatalog;
using ili2db::mapping::MappingOptions;
using ili2db::mapping::MappingPlanner;
using ili2db::schema::Backend;
using ili2db::schema::Column;
using ili2db::schema::Schema;
using ili2db::schema::SchemaLowerer;
using ili2db::schema::Table;

const char* kModel = R"ili(
INTERLIS 2.4;

MODEL PgIt (en)
  AT "mailto:ili2db-cpp@example.invalid" VERSION "2026-08-23" =

  DOMAIN
    Coord2 = COORD
      2460000.000 .. 2870000.000 [m],
      1045000.000 .. 1310000.000 [m];

  TOPIC Objects =
    OID AS INTERLIS.STANDARDOID;

    STRUCTURE Address =
      street : TEXT*40;
    END Address;

    CLASS Base =
      name : TEXT*30;
    END Base;

    CLASS Sub EXTENDS Base =
      weight : 0.0 .. 1000.0;
      geom : Coord2;
      arcLine : POLYLINE WITH (STRAIGHTS, ARCS) VERTEX Coord2;
      tags : LIST {0..*} OF TEXT*20;
      address : Address;
    END Sub;

    CLASS Other =
      label : TEXT*20;
    END Other;

    CLASS Holder =
      title : TEXT*20;
      ref : REFERENCE TO Other;
    END Holder;

    ASSOCIATION Links =
      manyFrom -- {0..*} Sub;
      manyTo -- {0..*} Other;
      remark : TEXT*40;
    END Links;
  END Objects;

END PgIt.
)ili";

std::string env(const char* name, const char* fallback) {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0' ? std::string(value)
                                                : std::string(fallback);
}

/// Stable type family of an introspected PostgreSQL type name.
std::string introspectedFamily(const std::string& dataType) {
    if (dataType == "bigint") {
        return "bigint";
    }
    if (dataType == "integer") {
        return "integer";
    }
    if (dataType == "boolean") {
        return "boolean";
    }
    if (dataType == "text") {
        return "text";
    }
    if (dataType == "uuid") {
        return "uuid";
    }
    if (dataType == "xml") {
        return "xml";
    }
    if (dataType == "bytea") {
        return "binary";
    }
    if (dataType == "date") {
        return "date";
    }
    if (dataType == "double precision") {
        return "double";
    }
    if (dataType.rfind("numeric(", 0) == 0) {
        return "numeric";
    }
    if (dataType.rfind("character varying(", 0) == 0) {
        return "varchar";
    }
    if (dataType.rfind("geometry(", 0) == 0) {
        return "geometry";
    }
    return dataType;
}

const IntrospectedTable* findIntrospected(
    const ili2db::db::IntrospectedSchema& introspected,
    const std::string& name) {
    for (const IntrospectedTable& table : introspected.tables) {
        if (table.name == name) {
            return &table;
        }
    }
    return nullptr;
}

const IntrospectedColumn* findColumn(const IntrospectedTable& table,
                                     const std::string& name) {
    for (const IntrospectedColumn& column : table.columns) {
        if (column.name == name) {
            return &column;
        }
    }
    return nullptr;
}

void compareIntrospected(ili2db::test::TestContext& context,
                         const Schema& lowered,
                         const ili2db::db::IntrospectedSchema& introspected) {
    for (const Table& table : lowered.tables) {
        const IntrospectedTable* actual =
            findIntrospected(introspected, table.name.name());
        TEST_CHECK(context, actual != nullptr);
        if (actual == nullptr) {
            std::fprintf(stderr, "  missing table: %s\n",
                         table.name.name().c_str());
            continue;
        }
        TEST_CHECK_EQ(context, actual->columns.size(), table.columns.size());
        for (const Column& column : table.columns) {
            const IntrospectedColumn* introspectedColumn =
                findColumn(*actual, column.name.name());
            TEST_CHECK(context, introspectedColumn != nullptr);
            if (introspectedColumn == nullptr) {
                std::fprintf(stderr, "  %s: missing column %s\n",
                             table.name.name().c_str(),
                             column.name.name().c_str());
                continue;
            }
            const std::string expected =
                ili2db::schema::dataTypeName(column.type);
            const std::string actualFamily =
                introspectedFamily(introspectedColumn->dataType);
            if (actualFamily != expected) {
                ++context.failures;
                ++context.checks;
                std::fprintf(stderr,
                             "  %s.%s: type %s != expected %s\n",
                             table.name.name().c_str(),
                             column.name.name().c_str(),
                             introspectedColumn->dataType.c_str(),
                             expected.c_str());
            } else {
                ++context.checks;
            }
            TEST_CHECK(context,
                       introspectedColumn->nullable == column.nullable);
        }

        // Primary key.
        if (!table.primaryKey.columns.empty()) {
            TEST_CHECK(context, !actual->columns.empty());
            const IntrospectedColumn* primary =
                findColumn(*actual, table.primaryKey.columns[0].name());
            TEST_CHECK(context, primary != nullptr);
            if (primary != nullptr) {
                TEST_CHECK(context, primary->primaryKey);
            }
        }

        // Foreign keys (names may differ, structure must match).
        TEST_CHECK_EQ(context, actual->foreignKeys.size(),
                      table.foreignKeys.size());

        // Indexes: PK index plus the lowered ones.
        TEST_CHECK(context, actual->indexes.size() >= table.indexes.size());
    }
}

void verifyGeometryMetadata(ili2db::test::TestContext& context,
                            const ili2db::db::IntrospectedSchema& introspected,
                            const std::string& schema) {
    (void)schema;
    const IntrospectedTable* sub = findIntrospected(introspected, "sub");
    TEST_CHECK(context, sub != nullptr);
    if (sub == nullptr) {
        return;
    }
    TEST_CHECK_EQ(context, sub->geometryColumns.size(), 2U);
    bool sawArcLine = false;
    bool sawGeom = false;
    for (const auto& geometry : sub->geometryColumns) {
        if (geometry.column == "geom") {
            sawGeom = true;
            TEST_CHECK_EQ(context, geometry.type, std::string("POINT"));
            TEST_CHECK_EQ(context, geometry.srid, 21781);
            TEST_CHECK_EQ(context, geometry.coordinateDimension, 2);
        }
        if (geometry.column == "arcline") {
            sawArcLine = true;
            TEST_CHECK_EQ(context, geometry.type,
                          std::string("COMPOUNDCURVE"));
            TEST_CHECK_EQ(context, geometry.srid, 21781);
            TEST_CHECK_EQ(context, geometry.coordinateDimension, 2);
        }
    }
    TEST_CHECK(context, sawGeom);
    TEST_CHECK(context, sawArcLine);
}

void verifyMetadataReadBack(
    ili2db::test::TestContext& context,
    ili2db::postgres::PgConnection& connection,
    const std::string& schema,
    const MappingCatalog& catalog,
    const ilic::ModelCompilation& compilation) {
    const ili2db::metadata::MetadataRepository repository(
        ili2db::metadata::MetadataDialect::PostgreSql, schema);
    ili2db::db::Connection& dbConnection = connection;

    // Settings: profile + all planned settings.
    std::map<std::string, std::string> settings;
    for (const auto& record : repository.readSettings(dbConnection)) {
        settings[record.key] = record.value;
    }
    TEST_CHECK_EQ(context, settings["ch.interlis.ili2db.cpp.profile"],
                  std::string("ili2db-smart2-v1"));
    TEST_CHECK_EQ(context, settings["ch.interlis.ili2db.cpp.arcStorage"],
                  std::string("PreserveCurves"));
    TEST_CHECK_EQ(context, settings["ch.interlis.ili2db.cpp.inheritance"],
                  std::string("Smart2V1"));

    // Class names.
    std::set<std::string> expectedClassNames;
    for (const auto& entry : catalog.metadataPlan().classNames) {
        expectedClassNames.insert(entry.iliName + "=" + entry.sqlName);
    }
    std::set<std::string> actualClassNames;
    for (const auto& record : repository.readClassNames(dbConnection)) {
        actualClassNames.insert(record.iliName + "=" + record.sqlName);
    }
    TEST_CHECK(context, actualClassNames == expectedClassNames);

    // Attribute names.
    std::set<std::string> expectedAttrNames;
    for (const auto& entry : catalog.metadataPlan().attributeNames) {
        expectedAttrNames.insert(entry.iliName + "|" + entry.ownerSqlTable +
                                 "|" + entry.sqlName);
    }
    std::set<std::string> actualAttrNames;
    for (const auto& record : repository.readAttributeNames(dbConnection)) {
        actualAttrNames.insert(record.iliName + "|" + record.ownerSqlTable +
                               "|" + record.sqlName);
    }
    TEST_CHECK(context, actualAttrNames == expectedAttrNames);

    // Inheritance edges.
    std::set<std::string> expectedEdges;
    for (const auto& entry : catalog.metadataPlan().inheritance) {
        if (entry.baseClass.has_value()) {
            expectedEdges.insert(entry.classIliName + "<" +
                                 *entry.baseClass);
        }
    }
    std::set<std::string> actualEdges;
    for (const auto& record : repository.readInheritance(dbConnection)) {
        actualEdges.insert(record.thisClass + "<" + record.superClass);
    }
    TEST_CHECK(context, actualEdges == expectedEdges);
    TEST_CHECK(context, !expectedEdges.empty());

    // Stored model sources (05-database-backends.md §8: content stored so
    // export needs no external model paths).
    const auto models = repository.readModels(dbConnection);
    TEST_CHECK_EQ(context, models.size(), 1U);
    if (!models.empty()) {
        TEST_CHECK_EQ(context, models[0].modelName, std::string("PgIt"));
        TEST_CHECK_EQ(context, models[0].iliVersion, std::string("2.4"));
        TEST_CHECK_EQ(context, models[0].content, std::string(kModel));
        TEST_CHECK_EQ(context, models[0].uri, std::string("PgIt.ili"));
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
    const std::string schema = "ili2db_it_" + port;

    // 1. Compile + plan + lower.
    ilic::ModelCompilationInput input;
    input.sources.push_back({"PgIt.ili", kModel, 0});
    input.request.roots.push_back("PgIt.ili");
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
    const ili2db::mapping::RelationalModel model = planner.plan();
    const MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(model);
    const Schema lowered = SchemaLowerer(Backend::Postgres).lower(model);

    // 2. Connect and create the schema in one transaction.
    ili2db::postgres::PgConnectionOptions connectionOptions;
    connectionOptions.host = host;
    connectionOptions.port = static_cast<std::uint16_t>(
        std::atoi(port.c_str()));
    connectionOptions.database = database;
    connectionOptions.user = user;
    connectionOptions.password = password;
    ili2db::postgres::PgConnection connection =
        ili2db::postgres::PgConnection::connect(connectionOptions);

    const ili2db::postgres::PostgresDialect dialect;
    try {
        connection.execute("DROP SCHEMA IF EXISTS " +
                           dialect.quoteIdentifier(schema) + " CASCADE");
    } catch (const ili2db::Ili2dbError&) {
        // Fresh database: schema did not exist yet.
    }

    std::unique_ptr<ili2db::db::Transaction> transaction =
        connection.beginTransaction();
    connection.execute("CREATE SCHEMA " + dialect.quoteIdentifier(schema));
    connection.execute("SET search_path TO " +
                       dialect.quoteIdentifier(schema) + ", public");
    ili2db::postgres::ensurePostgis(connection);
    for (const ili2db::schema::SqlStatement& statement :
         dialect.renderCreate(lowered)) {
        connection.execute(statement.sql);
    }
    std::vector<ili2db::metadata::StoredModelSource> sources;
    for (const ilic::CompiledModel& compiled :
         compilation.result().models) {
        // The implicit INTERLIS system model has no source file and no
        // content: only user-provided sources are persisted
        // (05-database-backends.md §8).
        if (compiled.uri == "INTERLIS" || compiled.uri.empty()) {
            continue;
        }
        sources.push_back(ili2db::metadata::StoredModelSource{
            compiled.uri, compiled.name, compiled.iliVersion, kModel});
    }
    const ili2db::metadata::MetadataRepository repository(
        ili2db::metadata::MetadataDialect::PostgreSql, schema);
    repository.writeMapping(connection, catalog, sources);
    transaction->commit();
    ++context.checks;

    // 3. Introspect and compare against the lowered schema.
    const ili2db::postgres::PgSchemaInspector inspector;
    const ili2db::db::IntrospectedSchema introspected =
        inspector.inspect(connection, schema);
    compareIntrospected(context, lowered, introspected);
    verifyGeometryMetadata(context, introspected, schema);

    // 4. Metadata must be readable directly after create (phase 5 exit
    //    criterion) and match the planned catalog.
    verifyMetadataReadBack(context, connection, schema, catalog,
                           compilation);

    // 5. Error case: creating the schema again must fail cleanly instead    //    of silently reusing it (05-database-backends.md §14).
    {
        bool threw = false;
        try {
            std::unique_ptr<ili2db::db::Transaction> second =
                connection.beginTransaction();
            for (const ili2db::schema::SqlStatement& statement :
                 dialect.renderCreate(lowered)) {
                connection.execute(statement.sql);
            }
            second->commit();
        } catch (const ili2db::Ili2dbError& error) {
            threw = error.code() == ili2db::ErrorCode::DatabaseError;
        }
        TEST_CHECK(context, threw);
    }

    // 6. Cleanup: drop the schema again (a fresh state per run).
    connection.execute("DROP SCHEMA IF EXISTS " +
                       dialect.quoteIdentifier(schema) + " CASCADE");

    return ili2db::test::exitCode(context);
}
