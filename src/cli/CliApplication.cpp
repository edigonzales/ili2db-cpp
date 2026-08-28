#include "ili2db/cli/CliApplication.h"

#include "ili2db/core/Config.h"
#include "ili2db/core/DependencyInfo.h"
#include "ili2db/core/Error.h"
#include "ili2db/core/Version.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/model/ModelInspection.h"
#include "ili2db/model/ModelView.h"
#if ILI2DB_ENABLE_POSTGRES
#include "ili2db/metadata/MetadataRepository.h"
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
#include "iox/ilic/IlicModelIndex.h"
#include "iox/Writer.h"
#endif
#if ILI2DB_ENABLE_GPKG
#include "ili2db/gpkg/GeoPackageCatalogWriter.h"
#include "ili2db/gpkg/GeoPackageDialect.h"
#include "ili2db/gpkg/GeoPackageInitializer.h"
#include "ili2db/gpkg/GpkgGeometryBinder.h"
#include "ili2db/gpkg/GpkgIdGenerator.h"
#include "ili2db/gpkg/GpkgImportMetadataWriter.h"
#include "ili2db/gpkg/SqliteConnection.h"
#include "ili2db/metadata/MetadataRepository.h"
#include "ili2db/schema/SchemaLowerer.h"
#include "ili2db/transfer/EventImporter.h"
#include "ili2db/transfer/ImportSession.h"
#include "iox/ilic/IlicModelIndex.h"
#endif

#include "ilic/Compiler.h"
#include "ilic/ModelCompilation.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ili2db {

namespace {

constexpr int kExitOk = 0;
constexpr int kExitNoCommand = 1;
constexpr int kExitUnknownCommand = 2;

std::string programBasename(const char* argv0) {
    std::string path = argv0 != nullptr ? argv0 : "ili2db";
    const auto slash = path.find_last_of("/\\");
    if (slash != std::string::npos) {
        path = path.substr(slash + 1);
    }
    constexpr std::string_view kExeSuffix = ".exe";
    if (path.size() > kExeSuffix.size() &&
        path.compare(path.size() - kExeSuffix.size(), kExeSuffix.size(),
                     kExeSuffix) == 0) {
        path.resize(path.size() - kExeSuffix.size());
    }
    return path;
}

void printDependency(std::FILE* out, const char* name, const char* version,
                     const char* commit) {
    std::fprintf(out, "  %-11s %s", name, version);
    if (commit != nullptr && commit[0] != '\0') {
        std::fprintf(out, " @ %s", commit);
    }
    std::fputc('\n', out);
}

void printVersion(const std::string& program) {
    std::printf("%s %s (ili2db-cpp)\n", program.c_str(), ili2db::version());
    printDependency(stdout, "ilic-fork:", DependencyInfo::ilicVersion,
                    DependencyInfo::ilicCommit);
    printDependency(stdout, "iox-cpp:", DependencyInfo::ioxVersion,
                    DependencyInfo::ioxCommit);
    std::printf("  dependency resolution: %s\n",
                DependencyInfo::resolutionMode);
}

void printBackendDoctorLine(std::FILE* out, BackendKind kind) {
    if (kind == BackendKind::Postgres) {
        std::fputs("  postgres backend: ", out);
#if ILI2DB_ENABLE_POSTGRES
        std::fprintf(out, "ok (libpq %d)\n",
                     ili2db::postgres::libpqVersion());
        std::fputs("  postgis connection: no connection attempted (use "
                   "create-schema against a running database)\n",
                   out);
#else
        std::fputs("not compiled in this build (build with "
                   "-DILI2DB_ENABLE_POSTGRES=ON)\n",
                   out);
        std::fputs("  postgis connection: skipped (backend not compiled)\n",
                   out);
#endif
    } else if (kind == BackendKind::GeoPackage) {
        std::fputs("  geopackage backend: ", out);
#if ILI2DB_ENABLE_GPKG
        std::fputs("ok (sqlite3)\n", out);
        std::fputs("  gpkg file access: no file opened (use create-schema "
                   "with --dbfile)\n",
                   out);
#else
        std::fputs("not compiled in this build (build with "
                   "-DILI2DB_ENABLE_GPKG=ON)\n",
                   out);
        std::fputs("  gpkg file access: skipped (backend not compiled)\n",
                   out);
#endif
    }
}

void printDoctor(const std::string& program, BackendKind backend) {
    std::printf("%s doctor\n", program.c_str());
    std::printf("  core: ok (%s)\n", ili2db::version());

    const char* ilicState =
        std::strcmp(DependencyInfo::ilicVersion, "unknown") == 0 ? "unknown"
                                                                 : "ok";
    std::printf("  ilic-fork: %s (%s)\n", ilicState,
                DependencyInfo::ilicVersion);
    const char* ioxState =
        std::strcmp(DependencyInfo::ioxVersion, "unknown") == 0 ? "unknown"
                                                                : "ok";
    std::printf("  iox-cpp: %s (%s)\n", ioxState, DependencyInfo::ioxVersion);

    if (backend == BackendKind::None) {
        printBackendDoctorLine(stdout, BackendKind::Postgres);
        printBackendDoctorLine(stdout, BackendKind::GeoPackage);
    } else {
        printBackendDoctorLine(stdout, backend);
    }
}

void printUsage(std::FILE* out, const std::string& program,
                BackendKind backend) {
    std::fprintf(out,
                 "Usage: %s <command>\n"
                 "\n"
                 "%s %s - ili2db-cpp INTERLIS-2 transfer\n"
                 "\n"
                 "Commands:\n"
                 "  version         Print version information of this program "
                 "and its dependencies\n"
                 "  doctor          Report build, dependency and backend "
                 "status\n"
                 "  inspect-model   Inspect INTERLIS model files as canonical "
                 "JSON\n"
                 "  inspect-mapping Inspect the relational mapping as "
                 "canonical JSON\n"
                 "  create-schema   Create the PostgreSQL/PostGIS schema "
                 "plus ili2db metadata\n"
                 "                  (alias: --schemaimport)\n"
                 "  import          Import an XTF file into an existing "
                 "schema\n"
                 "  export          Export a dataset from an existing "
                 "schema to XTF\n"
                 "  help            Show this help\n"
                 "\n"
                 "inspect-model options:\n"
                 "  --model <file>  INTERLIS model file (.ili), repeatable\n"
                 "  --format json   Output format (only json is supported)\n"
                 "\n"
                 "inspect-mapping options:\n"
                 "  --model <file>  INTERLIS model file (.ili), repeatable\n"
                 "  --format canonical-json\n"
                 "                  Output format (only canonical-json)\n"
                 "  --backend postgres|gpkg\n"
                 "                  Backend capabilities (default: postgres)\n"
                 "  --default-crs AUTHORITY:code\n"
                 "                  Default CRS for geometries without model "
                 "CRS (e.g. EPSG:21781)\n"
                 "\n"
                 "create-schema options:\n"
                 "  --model <file>  INTERLIS model file (.ili), repeatable\n"
                 "  --dbhost <host> Database host (default: localhost)\n"
                 "  --dbport <port> Database port (default: 5432)\n"
                 "  --dbdatabase <name>\n"
                 "                  Database name\n"
                 "  --dbusr <user>  Database user\n"
                 "  --dbpwd <pwd>   Database password (prefer the PGPASSWORD "
                 "environment variable)\n"
                 "  --dbschema <name>\n"
                 "                  Target schema (created when missing)\n"
                 "  --default-crs AUTHORITY:code\n"
                 "                  Default CRS for geometries without model "
                 "CRS (e.g. EPSG:21781)\n"
                 "  --create-postgis-extension\n"
                 "                  Run CREATE EXTENSION postgis when the "
                 "extension is missing\n"
                 "\n"
                 "import options:\n"
                 "  --model <file>  INTERLIS model file (.ili), repeatable\n"
                 "  --dbhost <host> Database host (default: localhost)\n"
                 "  --dbport <port> Database port (default: 5432)\n"
                 "  --dbdatabase <name>\n"
                 "                  Database name\n"
                 "  --dbusr <user>  Database user\n"
                 "  --dbpwd <pwd>   Database password (prefer the PGPASSWORD "
                 "environment variable)\n"
                 "  --dbschema <name>\n"
                 "                  Target schema (must exist)\n"
                 "  --dataset <name>\n"
                 "                  Dataset name (default: auto-generated)\n"
                 "  --default-crs AUTHORITY:code\n"
                 "                  Default CRS for geometries without model "
                 "CRS (e.g. EPSG:21781)\n"
                 "  <file.xtf>      XTF transfer file to import\n"
                 "\n"
                 "export options:\n"
                 "  --model <file>  INTERLIS model file (.ili), optional "
                 "when the schema stores the model content\n"
                 "  --dbhost <host> Database host (default: localhost)\n"
                 "  --dbport <port> Database port (default: 5432)\n"
                 "  --dbdatabase <name>\n"
                 "                  Database name\n"
                 "  --dbusr <user>  Database user\n"
                 "  --dbpwd <pwd>   Database password (prefer the PGPASSWORD "
                 "environment variable)\n"
                 "  --dbschema <name>\n"
                 "                  Source schema\n"
                 "  --dataset <name>\n"
                 "                  Dataset to export (required when the "
                 "schema holds several)\n"
                 "  <out.xtf>       Output XTF file\n",
                 program.c_str(), program.c_str(), ili2db::version());

    const char* backendNote = "";
    if (backend == BackendKind::Postgres) {
#if ILI2DB_ENABLE_POSTGRES
        backendNote =
            "\nBackend note: PostgreSQL/PostGIS support is compiled in; only "
            "the database itself needs to be reachable (e.g. docker compose "
            "-f docker/compose.yml up -d postgis).";
#else
        backendNote =
            "\nBackend note: PostgreSQL/PostGIS support is not compiled in "
            "this build (build with -DILI2DB_ENABLE_POSTGRES=ON).";
#endif
    } else if (backend == BackendKind::GeoPackage) {
        backendNote =
            "\nBackend note: GeoPackage/SQLite support is not compiled in "
            "this build yet (planned for phase 8).";
    } else {
        backendNote =
            "\nBackend note: unified frontend; use ili2pg for the "
            "PostgreSQL backend.";
    }
    std::fprintf(out,
                 "%s\n"
                 "\nExit codes:\n"
                 "  0  success\n"
                 "  1  no command given / internal error\n"
                 "  2  unknown command\n",
                 backendNote);
}

} // namespace

namespace {

/// Reads a model file; returns false with a diagnostic on failure.
bool readModelFile(const std::string& path, std::string& content) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::fprintf(stderr, "error: cannot read model file '%s'\n",
                     path.c_str());
        return false;
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    if (!input.good() && !input.eof()) {
        std::fprintf(stderr, "error: failed while reading model file '%s'\n",
                     path.c_str());
        return false;
    }
    content = buffer.str();
    return true;
}

void printCompilationDiagnostics(
    const ilic::ModelCompilation& compilation) {
    for (const ilic::Diagnostic& diagnostic :
         compilation.result().diagnostics) {
        std::fprintf(stderr, "error [%s]: %s\n", diagnostic.code.c_str(),
                     diagnostic.message.c_str());
        if (diagnostic.range.valid && !diagnostic.range.uri.empty()) {
            std::fprintf(stderr, "  at %s:%zu:%zu\n",
                         diagnostic.range.uri.c_str(),
                         diagnostic.range.start.line,
                         diagnostic.range.start.character);
        }
    }
    if (!compilation.result().missingModels.empty()) {
        std::fprintf(stderr, "error: missing models: %s\n",
                     compilation.result().missingModels[0].c_str());
    }
}

int runInspectModel(const std::vector<std::string>& modelFiles,
                    const std::string& format) {
    if (format != "json") {
        std::fprintf(stderr,
                     "error: unsupported format '%s' (only 'json' is "
                     "supported)\n",
                     format.c_str());
        return 2;
    }
    if (modelFiles.empty()) {
        std::fprintf(stderr,
                     "error: inspect-model requires at least one --model "
                     "<file>\n");
        return 2;
    }

    ilic::ModelCompilationInput input;
    for (const std::string& path : modelFiles) {
        std::string content;
        if (!readModelFile(path, content)) {
            return 1;
        }
        input.sources.push_back({path, std::move(content), 0});
        input.request.roots.push_back(path);
    }

    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        printCompilationDiagnostics(compilation);
        return 1;
    }

    const ili2db::model::ModelView view(compilation.models());
    const ili2db::model::ModelInspection inspection =
        ili2db::model::ModelInspection::build(view);
    const std::string json = ili2db::model::toCanonicalJson(inspection);
    std::fwrite(json.data(), 1, json.size(), stdout);
    return 0;
}

int runInspectMapping(const std::vector<std::string>& modelFiles,
                      const std::string& format,
                      const std::string& backend,
                      const std::optional<std::string>& defaultCrs) {
    if (format != "canonical-json") {
        std::fprintf(stderr,
                     "error: unsupported format '%s' (only "
                     "'canonical-json' is supported)\n",
                     format.c_str());
        return 2;
    }
    if (backend != "postgres" && backend != "gpkg") {
        std::fprintf(stderr,
                     "error: unsupported backend '%s' (supported: postgres, "
                     "gpkg)\n",
                     backend.c_str());
        return 2;
    }
    if (modelFiles.empty()) {
        std::fprintf(stderr,
                     "error: inspect-mapping requires at least one --model "
                     "<file>\n");
        return 2;
    }

    ilic::ModelCompilationInput input;
    for (const std::string& path : modelFiles) {
        std::string content;
        if (!readModelFile(path, content)) {
            return 1;
        }
        input.sources.push_back({path, std::move(content), 0});
        input.request.roots.push_back(path);
    }

    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        printCompilationDiagnostics(compilation);
        return 1;
    }

    try {
        const ili2db::model::ModelView view(compilation.models());
        const ili2db::mapping::BackendCapabilities capabilities =
            backend == "gpkg" ? ili2db::mapping::geoPackageCapabilities()
                              : ili2db::mapping::postgresCapabilities();
        ili2db::mapping::MappingOptions options;
        if (defaultCrs.has_value()) {
            const std::string& crs = *defaultCrs;
            const std::size_t colon = crs.find(':');
            if (colon == std::string::npos) {
                std::fprintf(stderr,
                             "error: --default-crs expects "
                             "AUTHORITY:code (e.g. EPSG:21781), got '%s'\n",
                             crs.c_str());
                return 2;
            }
            ili2db::mapping::CrsBinding binding;
            binding.authority = crs.substr(0, colon);
            binding.code = std::atoi(crs.substr(colon + 1).c_str());
            if (binding.code <= 0) {
                std::fprintf(stderr,
                             "error: --default-crs expects a positive "
                             "code, got '%s'\n",
                             crs.c_str());
                return 2;
            }
            options.defaultCrs = binding;
        }
        ili2db::mapping::MappingPlanner planner(view, options,
                                                capabilities);
        const ili2db::mapping::RelationalModel model = planner.plan();
        const std::string json = model.canonicalJson();
        std::fwrite(json.data(), 1, json.size(), stdout);
        return 0;
    } catch (const ili2db::Ili2dbError& error) {
        std::fprintf(stderr, "error: %s (%s)\n", error.what(),
                     ili2db::errorCodeName(error.code()));
        if (error.context().classFqn) {
            std::fprintf(stderr, "  class: %s\n",
                         error.context().classFqn->c_str());
        }
        if (error.context().propertyFqn) {
            std::fprintf(stderr, "  property: %s\n",
                         error.context().propertyFqn->c_str());
        }
        return 1;
    }
}

bool parseCrsOption(const std::string& text,
                    ili2db::mapping::CrsBinding& binding) {
    const std::size_t colon = text.find(':');
    if (colon == std::string::npos) {
        return false;
    }
    binding.authority = text.substr(0, colon);
    binding.code = std::atoi(text.substr(colon + 1).c_str());
    return binding.code > 0;
}

} // namespace

#if ILI2DB_ENABLE_POSTGRES
namespace {

struct CreateSchemaCliOptions final {
    std::string dbHost = "localhost";
    int dbPort = 5432;
    std::string dbDatabase;
    std::string dbUser;
    std::string dbPassword;
    std::string dbSchema;
    std::optional<ili2db::mapping::CrsBinding> defaultCrs;
    bool createPostgisExtension = false;
};

int runCreateSchema(const std::vector<std::string>& modelFiles,
                    const CreateSchemaCliOptions& options) {
    if (modelFiles.empty()) {
        std::fprintf(stderr,
                     "error: create-schema requires at least one --model "
                     "<file>\n");
        return 2;
    }
    if (options.dbDatabase.empty()) {
        std::fprintf(stderr, "error: create-schema requires --dbdatabase\n");
        return 2;
    }
    if (options.dbUser.empty()) {
        std::fprintf(stderr, "error: create-schema requires --dbusr\n");
        return 2;
    }
    if (options.dbSchema.empty()) {
        std::fprintf(stderr, "error: create-schema requires --dbschema\n");
        return 2;
    }

    // 1. Compile the models.
    ilic::ModelCompilationInput input;
    std::map<std::string, std::string> sourceContents;
    for (const std::string& path : modelFiles) {
        std::string content;
        if (!readModelFile(path, content)) {
            return 1;
        }
        sourceContents[path] = content;
        input.sources.push_back({path, std::move(content), 0});
        input.request.roots.push_back(path);
    }
    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        printCompilationDiagnostics(compilation);
        return 1;
    }

    // 2. Plan the mapping.
    const ili2db::model::ModelView view(compilation.models());
    ili2db::mapping::MappingOptions mappingOptions;
    if (options.defaultCrs.has_value()) {
        mappingOptions.defaultCrs = options.defaultCrs;
    }
    ili2db::mapping::MappingPlanner planner(
        view, mappingOptions,
        ili2db::mapping::postgresCapabilities());
    const ili2db::mapping::RelationalModel model = planner.plan();
    const ili2db::mapping::MappingCatalog catalog =
        ili2db::mapping::MappingCatalog::fromRelationalModel(model);

    // 3. Lower into the physical schema IR.
    const ili2db::schema::SchemaLowerer lowerer(
        ili2db::schema::Backend::Postgres);
    const ili2db::schema::Schema schema = lowerer.lower(model);

    // 4. Create the schema in one transaction (06-implementation-phases.md
    //    phase 5 exit criterion).
    ili2db::postgres::PgConnectionOptions connectionOptions;
    connectionOptions.host = options.dbHost;
    connectionOptions.port = static_cast<std::uint16_t>(options.dbPort);
    connectionOptions.database = options.dbDatabase;
    connectionOptions.user = options.dbUser;
    connectionOptions.password = options.dbPassword;
    ili2db::postgres::PgConnection connection =
        ili2db::postgres::PgConnection::connect(connectionOptions);

    const ili2db::postgres::PostgresDialect dialect;
    std::size_t dataTables = 0;
    std::size_t metadataTables = 0;
    for (const ili2db::schema::Table& table : schema.tables) {
        if (table.name.name().rfind("t_ili2db_", 0) == 0) {
            ++metadataTables;
        } else {
            ++dataTables;
        }
    }

    std::unique_ptr<ili2db::db::Transaction> transaction =
        connection.beginTransaction();
    connection.execute("CREATE SCHEMA IF NOT EXISTS " +
                       dialect.quoteIdentifier(options.dbSchema));
    connection.execute("SET search_path TO " +
                       dialect.quoteIdentifier(options.dbSchema) + ", public");
    ili2db::postgres::ensurePostgis(connection,
                                    options.createPostgisExtension);
    for (const ili2db::schema::SqlStatement& statement :
         dialect.renderCreate(schema)) {
        connection.execute(statement.sql);
    }

    std::vector<ili2db::metadata::StoredModelSource> modelSources;
    for (const ilic::CompiledModel& compiled :
         compilation.result().models) {
        // The implicit INTERLIS system model has no source file and no
        // content: only user-provided sources are persisted
        // (05-database-backends.md §8).
        if (compiled.uri == "INTERLIS" || compiled.uri.empty()) {
            continue;
        }
        ili2db::metadata::StoredModelSource source;
        source.uri = compiled.uri;
        source.modelName = compiled.name;
        source.iliVersion = compiled.iliVersion;
        const auto content = sourceContents.find(compiled.uri);
        if (content != sourceContents.end()) {
            source.content = content->second;
        }
        modelSources.push_back(std::move(source));
    }
    const ili2db::metadata::MetadataRepository repository(
        ili2db::metadata::MetadataDialect::PostgreSql, options.dbSchema);
    repository.writeMapping(connection, catalog, modelSources);
    transaction->commit();

    std::printf("schema '%s' created in database '%s': %zu data tables, "
                "%zu metadata tables\n",
                options.dbSchema.c_str(), options.dbDatabase.c_str(),
                dataTables, metadataTables);
    return 0;
}

int runImport(const std::vector<std::string>& modelFiles,
              const CreateSchemaCliOptions& options,
              const std::string& xtfPath,
              const std::optional<std::string>& datasetName) {
    if (modelFiles.empty()) {
        std::fprintf(stderr,
                     "error: import requires at least one --model <file>\n");
        return 2;
    }
    if (xtfPath.empty()) {
        std::fprintf(stderr, "error: import requires an XTF file\n");
        return 2;
    }
    if (options.dbDatabase.empty() || options.dbUser.empty() ||
        options.dbSchema.empty()) {
        std::fprintf(stderr,
                     "error: import requires --dbdatabase, --dbusr and "
                     "--dbschema\n");
        return 2;
    }

    // 1. Compile and plan (same pipeline as create-schema; the DB
    //    metadata read-back verification arrives in phase 7).
    ilic::ModelCompilationInput input;
    for (const std::string& path : modelFiles) {
        std::string content;
        if (!readModelFile(path, content)) {
            return 1;
        }
        input.sources.push_back({path, std::move(content), 0});
        input.request.roots.push_back(path);
    }
    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        printCompilationDiagnostics(compilation);
        return 1;
    }

    const ili2db::model::ModelView view(compilation.models());
    ili2db::mapping::MappingOptions mappingOptions;
    if (options.defaultCrs.has_value()) {
        mappingOptions.defaultCrs = options.defaultCrs;
    }
    ili2db::mapping::MappingPlanner planner(
        view, mappingOptions,
        ili2db::mapping::postgresCapabilities());
    const ili2db::mapping::MappingCatalog catalog =
        ili2db::mapping::MappingCatalog::fromRelationalModel(planner.plan());

    // 2. Connect and scope the session to the target schema.
    ili2db::postgres::PgConnectionOptions connectionOptions;
    connectionOptions.host = options.dbHost;
    connectionOptions.port = static_cast<std::uint16_t>(options.dbPort);
    connectionOptions.database = options.dbDatabase;
    connectionOptions.user = options.dbUser;
    connectionOptions.password = options.dbPassword;
    ili2db::postgres::PgConnection connection =
        ili2db::postgres::PgConnection::connect(connectionOptions);

    const ili2db::postgres::PostgresDialect dialect;
    connection.execute("SET search_path TO " +
                       dialect.quoteIdentifier(options.dbSchema) +
                       ", public");

    // 3. Stream the XTF through the model-aware reader into the session.
    std::ifstream xtfInput(xtfPath, std::ios::binary);
    if (!xtfInput) {
        std::fprintf(stderr, "error: cannot read XTF file '%s'\n",
                     xtfPath.c_str());
        return 1;
    }

    iox::ilic::IlicXtfReaderOptions readerOptions;
    readerOptions.xtf.sourceName = xtfPath;
    readerOptions.rejectUnknownTopics = true;
    readerOptions.rejectUnknownClasses = true;
    // Lenient properties: embedded association attributes are not model
    // properties for the pinned reader baseline; the row encoders fail
    // closed on attributes the mapping does not cover.
    readerOptions.rejectUnknownProperties = false;
    iox::ilic::IlicXtfReader reader(compilation.models(), readerOptions);

    ili2db::transfer::ImportOptions importOptions;
    importOptions.datasetName = datasetName;
    ili2db::postgres::PgIdGenerator idGenerator(connection);
    ili2db::postgres::PostgisGeometryBinder geometryBinder;
    ili2db::postgres::PgImportMetadataWriter metadataWriter(
        options.dbSchema);
    ili2db::transfer::ImportSession session(connection, dialect, catalog,
                                            idGenerator, geometryBinder,
                                            metadataWriter,
                                            importOptions);
    ili2db::transfer::EventImporter importer(session);

    try {
        char buffer[64 * 1024];
        while (!reader.isFinished()) {
            const iox::ReadOutcome outcome = reader.next();
            switch (outcome.progress) {
            case iox::ReaderProgress::Event:
                importer.accept(*outcome.event);
                break;
            case iox::ReaderProgress::NeedInput:
                xtfInput.read(buffer, sizeof(buffer));
                if (xtfInput.gcount() > 0) {
                    reader.feed(iox::ByteView(
                        reinterpret_cast<const std::uint8_t*>(buffer),
                        static_cast<std::size_t>(xtfInput.gcount())));
                } else {
                    reader.finish();
                }
                break;
            case iox::ReaderProgress::End:
                break;
            }
        }
    } catch (const ili2db::Ili2dbError&) {
        session.rollback();
        throw;
    }
    for (const iox::Diagnostic& diagnostic : reader.takeDiagnostics()) {
        std::fprintf(stderr, "warning: %s\n",
                     diagnostic.message.c_str());
    }

    if (session.state() !=
        ili2db::transfer::ImportState::Finished) {
        session.rollback();
        std::fprintf(stderr,
                     "error: transfer ended without a proper end event\n");
        return 1;
    }

    const ili2db::transfer::ImportReport report = session.report();
    std::printf("imported %llu objects in %llu baskets (%llu ms, dataset "
                "'%s')\n",
                static_cast<unsigned long long>(report.objects),
                static_cast<unsigned long long>(report.baskets),
                static_cast<unsigned long long>(report.duration.count()),
                datasetName.value_or("auto").c_str());
    return 0;
}

/// OStreamSink: adapts iox::OutputSink to an ostream (CLI file output).
class OStreamSink final : public iox::OutputSink {
public:
    explicit OStreamSink(std::ostream& stream) : stream_(stream) {}

    std::size_t write(const void* data, std::size_t size) override {
        stream_.write(static_cast<const char*>(data),
                      static_cast<std::streamsize>(size));
        return size;
    }

    void flush() override { stream_.flush(); }

private:
    std::ostream& stream_;
};

int runExport(const std::vector<std::string>& modelFiles,
              const CreateSchemaCliOptions& options,
              const std::string& xtfPath,
              const std::optional<std::string>& datasetName) {
    if (options.dbDatabase.empty() || options.dbUser.empty() ||
        options.dbSchema.empty()) {
        std::fprintf(stderr,
                     "error: export requires --dbdatabase, --dbusr and "
                     "--dbschema\n");
        return 2;
    }
    if (xtfPath.empty()) {
        std::fprintf(stderr, "error: export requires an output XTF file\n");
        return 2;
    }

    ili2db::postgres::PgConnectionOptions connectionOptions;
    connectionOptions.host = options.dbHost;
    connectionOptions.port = static_cast<std::uint16_t>(options.dbPort);
    connectionOptions.database = options.dbDatabase;
    connectionOptions.user = options.dbUser;
    connectionOptions.password = options.dbPassword;
    ili2db::postgres::PgConnection connection =
        ili2db::postgres::PgConnection::connect(connectionOptions);

    const ili2db::postgres::PostgresDialect dialect;
    connection.execute("SET search_path TO " +
                       dialect.quoteIdentifier(options.dbSchema) +
                       ", public");
    const ili2db::metadata::MetadataRepository repository(
        ili2db::metadata::MetadataDialect::PostgreSql, options.dbSchema);

    // 1. Model sources: prefer the content stored in T_ILI2DB_MODEL
    //    (05 §8: export must not depend on external model paths); fall
    //    back to --model files.
    ilic::ModelCompilationInput input;
    const std::vector<ili2db::metadata::StoredModelSource> stored =
        repository.readModels(connection);
    if (!stored.empty()) {
        for (const ili2db::metadata::StoredModelSource& source : stored) {
            if (source.content.empty()) {
                std::fprintf(stderr,
                             "error: model '%s' is stored without content; "
                             "pass --model files explicitly\n",
                             source.modelName.c_str());
                return 1;
            }
            input.sources.push_back(
                {source.uri, source.content, 0});
            input.request.roots.push_back(source.uri);
        }
    } else {
        if (modelFiles.empty()) {
            std::fprintf(stderr,
                         "error: no stored model sources in the schema; "
                         "pass at least one --model <file>\n");
            return 2;
        }
        for (const std::string& path : modelFiles) {
            std::string content;
            if (!readModelFile(path, content)) {
                return 1;
            }
            input.sources.push_back({path, std::move(content), 0});
            input.request.roots.push_back(path);
        }
    }
    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        printCompilationDiagnostics(compilation);
        return 1;
    }

    // 2. Rebuild the mapping options from the stored settings (the exit
    //    criterion: no mapping flags required on export).
    ili2db::mapping::MappingOptions mappingOptions;
    for (const ili2db::metadata::SettingRecord& record :
         repository.readSettings(connection)) {
        if (record.key == "ch.interlis.ili2db.cpp.defaultCrs") {
            ili2db::mapping::CrsBinding binding;
            if (!parseCrsOption(record.value, binding)) {
                std::fprintf(stderr,
                             "error: invalid stored default CRS '%s'\n",
                             record.value.c_str());
                return 1;
            }
            mappingOptions.defaultCrs = binding;
        }
    }

    const ili2db::model::ModelView view(compilation.models());
    ili2db::mapping::MappingPlanner planner(
        view, mappingOptions,
        ili2db::mapping::postgresCapabilities());
    const ili2db::mapping::MappingCatalog catalog =
        ili2db::mapping::MappingCatalog::fromRelationalModel(planner.plan());

    // 3. The stored metadata must match the planned mapping (02 §4.3).
    repository.verifyMapping(connection, catalog);

    // 4. Dataset and baskets in deterministic order (04 §20).
    const std::vector<ili2db::metadata::DatasetRecord> datasets =
        repository.readDatasets(connection);
    const ili2db::metadata::DatasetRecord* selected = nullptr;
    if (datasetName.has_value()) {
        for (const auto& dataset : datasets) {
            if (dataset.name == *datasetName) {
                selected = &dataset;
                break;
            }
        }
        if (selected == nullptr) {
            std::fprintf(stderr, "error: dataset '%s' not found\n",
                         datasetName->c_str());
            return 1;
        }
    } else {
        if (datasets.empty()) {
            std::fprintf(stderr, "error: the schema contains no datasets\n");
            return 1;
        }
        if (datasets.size() > 1) {
            std::fprintf(stderr,
                         "error: the schema contains %zu datasets; select "
                         "one with --dataset\n",
                         datasets.size());
            return 1;
        }
        selected = &datasets.front();
    }
    const std::vector<ili2db::metadata::BasketRecord> baskets =
        repository.readBaskets(connection, selected->sqlId);

    // 5. Stream to the writer.
    std::ofstream output(xtfPath, std::ios::binary);
    if (!output) {
        std::fprintf(stderr, "error: cannot write XTF file '%s'\n",
                     xtfPath.c_str());
        return 1;
    }
    iox::ilic::IlicXtfWriterOptions writerOptions;
    writerOptions.xtf.version = iox::XtfVersion::V23;
    for (const ilic::CompiledModel& model : compilation.result().models) {
        if (model.iliVersion == "2.4") {
            writerOptions.xtf.version = iox::XtfVersion::V24;
        }
    }
    writerOptions.xtf.pretty = false;
    // Embedded association attributes are not model properties for the
    // pinned writer baseline; they pass through with a warning (the
    // encoders/assemblers are the correctness layer).
    writerOptions.rejectUnknownProperties = false;
    std::shared_ptr<OStreamSink> sink =
        std::make_shared<OStreamSink>(output);
    iox::ilic::IlicXtfWriter writer(compilation.models(), sink,
                                    writerOptions);

    ili2db::transfer::ExportOptions exportOptions;
    exportOptions.datasetName = selected->name;
    exportOptions.xtfVersion = writerOptions.xtf.version;
    ili2db::transfer::ExportSession session(
        connection, dialect, catalog, exportOptions,
        ili2db::transfer::DatasetRow{selected->sqlId, selected->name},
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
    for (const ilic::CompiledModel& model : compilation.result().models) {
        if (model.name == "INTERLIS" || model.uri.empty()) {
            continue;
        }
        iox::ModelEntry entry{model.name, model.iliVersion, model.uri, {}};
        if (writerOptions.xtf.version == iox::XtfVersion::V24) {
            // Model namespace per the XTF 2.4 convention
            // (matches the pinned reader's namespace handling).
            entry.xmlNamespace = iox::XmlQualifiedName(
                "http://www.interlis.ch/xtf/2.4/" + model.name,
                model.name);
        }
        modelEntries.push_back(std::move(entry));
    }
    const ili2db::transfer::ExportReport report =
        session.run(writer, modelEntries);

    std::printf("exported %llu objects in %llu baskets to '%s' "
                "(%llu ms)\n",
                static_cast<unsigned long long>(report.objects),
                static_cast<unsigned long long>(report.baskets),
                xtfPath.c_str(),
                static_cast<unsigned long long>(report.duration.count()));
    return 0;
}

} // namespace
#endif

#if ILI2DB_ENABLE_GPKG
namespace {

std::string upperGeometryTypeName(ili2db::schema::GeometryKind kind) {
    std::string name = ili2db::schema::geometryKindName(kind);
    for (char& character : name) {
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    return name;
}

int runGpkgCreateSchema(const std::vector<std::string>& modelFiles,
                        const std::string& dbFile,
                        const std::optional<ili2db::mapping::CrsBinding>&
                            defaultCrs) {
    if (modelFiles.empty() || dbFile.empty()) {
        std::fprintf(stderr,
                     "error: create-schema requires --model <file> and "
                     "--dbfile <file.gpkg>\n");
        return 2;
    }

    ilic::ModelCompilationInput input;
    std::map<std::string, std::string> sourceContents;
    for (const std::string& path : modelFiles) {
        std::string content;
        if (!readModelFile(path, content)) {
            return 1;
        }
        sourceContents[path] = content;
        input.sources.push_back({path, std::move(content), 0});
        input.request.roots.push_back(path);
    }
    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        printCompilationDiagnostics(compilation);
        return 1;
    }

    const ili2db::model::ModelView view(compilation.models());
    ili2db::mapping::MappingOptions mappingOptions;
    mappingOptions.defaultCrs = defaultCrs;
    ili2db::mapping::MappingPlanner planner(
        view, mappingOptions,
        ili2db::mapping::geoPackageCapabilities());
    const ili2db::mapping::MappingCatalog catalog =
        ili2db::mapping::MappingCatalog::fromRelationalModel(planner.plan());
    const ili2db::schema::SchemaLowerer lowerer(
        ili2db::schema::Backend::GeoPackage);
    const ili2db::schema::Schema schema =
        lowerer.lower(catalog.relationalModel());

    const bool existed = [&] {
        std::ifstream probe(dbFile, std::ios::binary);
        return probe.good();
    }();

    ili2db::gpkg::SqliteOptions sqliteOptions;
    sqliteOptions.path = dbFile;
    ili2db::gpkg::SqliteConnection connection =
        ili2db::gpkg::SqliteConnection::open(sqliteOptions);
    const ili2db::gpkg::GeoPackageInitializer initializer;
    const ili2db::gpkg::GeoPackageDialect dialect;

    if (existed) {
        initializer.verifyExisting(connection);
        auto cursor = connection.query(
            "SELECT count(*) FROM sqlite_master WHERE type='table' AND "
            "name NOT LIKE 'gpkg_%' AND name NOT LIKE 'sqlite_%'",
            {});
        if (cursor->next() && !cursor->isNull(0)) {
            const ili2db::db::DbValue countValue = cursor->value(0);
            const auto* count =
                std::get_if<std::int64_t>(&countValue);
            if (count != nullptr && *count > 0) {
                std::fprintf(stderr,
                             "error: the GeoPackage '%s' already contains "
                             "data tables; refusing to create a schema "
                             "over an existing container\n",
                             dbFile.c_str());
                return 1;
            }
        }
    }

    std::size_t dataTables = 0;
    for (const ili2db::schema::Table& table : schema.tables) {
        if (table.name.name().rfind("t_ili2db_", 0) != 0) {
            ++dataTables;
        }
    }

    std::unique_ptr<ili2db::db::Transaction> transaction =
        connection.beginTransaction();
    if (!existed) {
        initializer.initialize(connection);
    }
    connection.execute("PRAGMA foreign_keys = ON");
    for (const ili2db::schema::SqlStatement& statement :
         dialect.renderCreate(schema)) {
        connection.execute(statement.sql);
    }

    // Container metadata: features/attributes + geometry columns +
    // SRS rows + non-linear extension registrations (05 §6.5/§6.4).
    const ili2db::gpkg::GeoPackageCatalogWriter catalogWriter;
    for (const ili2db::schema::Table& table : schema.tables) {
        if (table.name.name().rfind("t_ili2db_", 0) == 0 ||
            !table.mappingId.has_value()) {
            continue;
        }
        bool hasGeometry = false;
        std::optional<int> srsId;
        for (const ili2db::schema::Column& column : table.columns) {
            const auto* geometry =
                std::get_if<ili2db::schema::GeometryType>(&column.type);
            if (geometry != nullptr) {
                hasGeometry = true;
                if (!srsId.has_value()) {
                    srsId = geometry->srid;
                }
            }
        }
        catalogWriter.registerTable(
            connection, table.name.name(),
            hasGeometry ? "features" : "attributes", table.name.name(),
            srsId.value_or(0));
        for (const ili2db::schema::Column& column : table.columns) {
            const auto* geometry =
                std::get_if<ili2db::schema::GeometryType>(&column.type);
            if (geometry == nullptr) {
                continue;
            }
            catalogWriter.registerGeometry(
                connection, table.name.name(), column.name.name(),
                upperGeometryTypeName(geometry->kind), geometry->srid,
                geometry->dimension);
        }
    }

    std::vector<ili2db::metadata::StoredModelSource> modelSources;
    for (const ilic::CompiledModel& compiled :
         compilation.result().models) {
        if (compiled.uri == "INTERLIS" || compiled.uri.empty()) {
            continue;
        }
        ili2db::metadata::StoredModelSource source;
        source.uri = compiled.uri;
        source.modelName = compiled.name;
        source.iliVersion = compiled.iliVersion;
        const auto content = sourceContents.find(compiled.uri);
        if (content != sourceContents.end()) {
            source.content = content->second;
        }
        modelSources.push_back(std::move(source));
    }
    const ili2db::metadata::MetadataRepository repository(
        ili2db::metadata::MetadataDialect::GeoPackage, "");
    repository.writeMapping(connection, catalog, modelSources);
    transaction->commit();

    std::printf("schema created in '%s': %zu data tables\n",
                dbFile.c_str(), dataTables);
    return 0;
}

int runGpkgImport(const std::vector<std::string>& modelFiles,
                  const std::string& dbFile,
                  const std::optional<std::string>& datasetName,
                  const std::string& xtfPath,
                  const std::optional<ili2db::mapping::CrsBinding>&
                      defaultCrs) {
    if (modelFiles.empty() || dbFile.empty() || xtfPath.empty()) {
        std::fprintf(stderr,
                     "error: import requires --model <file>, --dbfile "
                     "<file.gpkg> and an XTF file\n");
        return 2;
    }

    ilic::ModelCompilationInput input;
    for (const std::string& path : modelFiles) {
        std::string content;
        if (!readModelFile(path, content)) {
            return 1;
        }
        input.sources.push_back({path, std::move(content), 0});
        input.request.roots.push_back(path);
    }
    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        printCompilationDiagnostics(compilation);
        return 1;
    }
    const ili2db::model::ModelView view(compilation.models());
    ili2db::mapping::MappingOptions mappingOptions;
    mappingOptions.defaultCrs = defaultCrs;
    ili2db::mapping::MappingPlanner planner(
        view, mappingOptions,
        ili2db::mapping::geoPackageCapabilities());
    const ili2db::mapping::MappingCatalog catalog =
        ili2db::mapping::MappingCatalog::fromRelationalModel(planner.plan());

    ili2db::gpkg::SqliteOptions sqliteOptions;
    sqliteOptions.path = dbFile;
    ili2db::gpkg::SqliteConnection connection =
        ili2db::gpkg::SqliteConnection::open(sqliteOptions);
    const ili2db::gpkg::GeoPackageDialect dialect;
    connection.execute("PRAGMA foreign_keys = ON");

    std::ifstream xtfInput(xtfPath, std::ios::binary);
    if (!xtfInput) {
        std::fprintf(stderr, "error: cannot read XTF file '%s'\n",
                     xtfPath.c_str());
        return 1;
    }

    iox::ilic::IlicXtfReaderOptions readerOptions;
    readerOptions.xtf.sourceName = xtfPath;
    readerOptions.rejectUnknownTopics = true;
    readerOptions.rejectUnknownClasses = true;
    readerOptions.rejectUnknownProperties = false;
    iox::ilic::IlicXtfReader reader(compilation.models(), readerOptions);

    ili2db::transfer::ImportOptions importOptions;
    importOptions.datasetName = datasetName;
    ili2db::gpkg::GpkgIdGenerator idGenerator(connection, catalog);
    ili2db::gpkg::GpkgGeometryBinder geometryBinder;
    ili2db::gpkg::GpkgImportMetadataWriter metadataWriter;
    ili2db::transfer::ImportSession session(connection, dialect, catalog,
                                            idGenerator, geometryBinder,
                                            metadataWriter, importOptions);
    ili2db::transfer::EventImporter importer(session);

    try {
        char buffer[64 * 1024];
        while (!reader.isFinished()) {
            const iox::ReadOutcome outcome = reader.next();
            switch (outcome.progress) {
            case iox::ReaderProgress::Event:
                importer.accept(*outcome.event);
                break;
            case iox::ReaderProgress::NeedInput:
                xtfInput.read(buffer, sizeof(buffer));
                if (xtfInput.gcount() > 0) {
                    reader.feed(iox::ByteView(
                        reinterpret_cast<const std::uint8_t*>(buffer),
                        static_cast<std::size_t>(xtfInput.gcount())));
                } else {
                    reader.finish();
                }
                break;
            case iox::ReaderProgress::End:
                break;
            }
        }
    } catch (const ili2db::Ili2dbError&) {
        session.rollback();
        throw;
    }

    if (session.state() !=
        ili2db::transfer::ImportState::Finished) {
        session.rollback();
        std::fprintf(stderr,
                     "error: transfer ended without a proper end event\n");
        return 1;
    }
    const ili2db::transfer::ImportReport report = session.report();
    std::printf("imported %llu objects in %llu baskets into '%s' "
                "(%llu ms)\n",
                static_cast<unsigned long long>(report.objects),
                static_cast<unsigned long long>(report.baskets),
                dbFile.c_str(),
                static_cast<unsigned long long>(report.duration.count()));
    return 0;
}

} // namespace
#endif

int CliApplication::run(int argc, char** argv) {
    const std::string program = programBasename(argc > 0 ? argv[0] : nullptr);

    if (argc < 2) {
        printUsage(stderr, program, backend_);
        return kExitNoCommand;
    }

    const std::string command = argv[1];
    if (command == "version" || command == "--version") {
        printVersion(program);
        return kExitOk;
    }
    if (command == "doctor") {
        printDoctor(program, backend_);
        return kExitOk;
    }
    if (command == "help" || command == "--help" || command == "-h") {
        printUsage(stdout, program, backend_);
        return kExitOk;
    }
    if (command == "inspect-model") {
        std::vector<std::string> models;
        std::string format = "json";
        for (int i = 2; i < argc; ++i) {
            const std::string_view option = argv[i];
            if (option == "--model" && i + 1 < argc) {
                models.emplace_back(argv[++i]);
            } else if (option.rfind("--model=", 0) == 0) {
                models.emplace_back(option.substr(8));
            } else if (option == "--format" && i + 1 < argc) {
                format = argv[++i];
            } else if (option.rfind("--format=", 0) == 0) {
                format = std::string(option.substr(9));
            } else {
                std::fprintf(stderr, "%s: unknown option '%s'\n",
                             program.c_str(), argv[i]);
                std::fprintf(stderr, "Run '%s help' for usage.\n",
                             program.c_str());
                return kExitUnknownCommand;
            }
        }
        return runInspectModel(models, format);
    }
    if (command == "inspect-mapping") {
        std::vector<std::string> models;
        std::string format = "canonical-json";
        std::string backend = "postgres";
        std::optional<std::string> defaultCrs;
        for (int i = 2; i < argc; ++i) {
            const std::string_view option = argv[i];
            if (option == "--model" && i + 1 < argc) {
                models.emplace_back(argv[++i]);
            } else if (option.rfind("--model=", 0) == 0) {
                models.emplace_back(option.substr(8));
            } else if (option == "--format" && i + 1 < argc) {
                format = argv[++i];
            } else if (option.rfind("--format=", 0) == 0) {
                format = std::string(option.substr(9));
            } else if (option == "--backend" && i + 1 < argc) {
                backend = argv[++i];
            } else if (option.rfind("--backend=", 0) == 0) {
                backend = std::string(option.substr(10));
            } else if (option == "--default-crs" && i + 1 < argc) {
                defaultCrs = std::string(argv[++i]);
            } else if (option.rfind("--default-crs=", 0) == 0) {
                defaultCrs = std::string(option.substr(14));
            } else {
                std::fprintf(stderr, "%s: unknown option '%s'\n",
                             program.c_str(), argv[i]);
                std::fprintf(stderr, "Run '%s help' for usage.\n",
                             program.c_str());
                return kExitUnknownCommand;
            }
        }
        return runInspectMapping(models, format, backend, defaultCrs);
    }

    if (command == "create-schema" || command == "--schemaimport") {
        if (backend_ == BackendKind::GeoPackage) {
#if !ILI2DB_ENABLE_GPKG
            std::fprintf(stderr,
                         "error: this build has no GeoPackage support "
                         "compiled in (build with "
                         "-DILI2DB_ENABLE_GPKG=ON)\n");
            return 2;
#else
            std::vector<std::string> models;
            std::string dbFile;
            std::optional<std::string> defaultCrs;
            for (int i = 2; i < argc; ++i) {
                const std::string_view option = argv[i];
                if (option == "--model" && i + 1 < argc) {
                    models.emplace_back(argv[++i]);
                } else if (option.rfind("--model=", 0) == 0) {
                    models.emplace_back(option.substr(8));
                } else if (option == "--dbfile" && i + 1 < argc) {
                    dbFile = argv[++i];
                } else if (option.rfind("--dbfile=", 0) == 0) {
                    dbFile = std::string(option.substr(9));
                } else if (option == "--default-crs" && i + 1 < argc) {
                    defaultCrs = std::string(argv[++i]);
                } else if (option.rfind("--default-crs=", 0) == 0) {
                    defaultCrs = std::string(option.substr(14));
                } else {
                    std::fprintf(stderr, "%s: unknown option '%s'\n",
                                 program.c_str(), argv[i]);
                    std::fprintf(stderr, "Run '%s help' for usage.\n",
                                 program.c_str());
                    return kExitUnknownCommand;
                }
            }
            std::optional<ili2db::mapping::CrsBinding> crs;
            if (defaultCrs.has_value()) {
                ili2db::mapping::CrsBinding binding;
                if (!parseCrsOption(*defaultCrs, binding)) {
                    std::fprintf(stderr,
                                 "error: --default-crs expects "
                                 "AUTHORITY:code (e.g. EPSG:21781), got "
                                 "'%s'\n",
                                 defaultCrs->c_str());
                    return 2;
                }
                crs = binding;
            }
            try {
                return runGpkgCreateSchema(models, dbFile, crs);
            } catch (const ili2db::Ili2dbError& error) {
                std::fprintf(stderr, "error: %s (%s)\n", error.what(),
                             ili2db::errorCodeName(error.code()));
                return 1;
            }
#endif
        }
#if !ILI2DB_ENABLE_POSTGRES
        std::fprintf(stderr,
                     "error: this build has no PostgreSQL support compiled "
                     "in (build with -DILI2DB_ENABLE_POSTGRES=ON)\n");
        return 2;
#else
        std::vector<std::string> models;
        CreateSchemaCliOptions options;
        std::optional<std::string> defaultCrs;
        std::string backend;
        for (int i = 2; i < argc; ++i) {
            const std::string_view option = argv[i];
            if (option == "--model" && i + 1 < argc) {
                models.emplace_back(argv[++i]);
            } else if (option.rfind("--model=", 0) == 0) {
                models.emplace_back(option.substr(8));
            } else if (option == "--dbhost" && i + 1 < argc) {
                options.dbHost = argv[++i];
            } else if (option.rfind("--dbhost=", 0) == 0) {
                options.dbHost = std::string(option.substr(9));
            } else if (option == "--dbport" && i + 1 < argc) {
                options.dbPort = std::atoi(argv[++i]);
            } else if (option.rfind("--dbport=", 0) == 0) {
                options.dbPort =
                    std::atoi(std::string(option.substr(9)).c_str());
            } else if (option == "--dbdatabase" && i + 1 < argc) {
                options.dbDatabase = argv[++i];
            } else if (option.rfind("--dbdatabase=", 0) == 0) {
                options.dbDatabase = std::string(option.substr(13));
            } else if (option == "--dbusr" && i + 1 < argc) {
                options.dbUser = argv[++i];
            } else if (option.rfind("--dbusr=", 0) == 0) {
                options.dbUser = std::string(option.substr(8));
            } else if (option == "--dbpwd" && i + 1 < argc) {
                options.dbPassword = argv[++i];
            } else if (option.rfind("--dbpwd=", 0) == 0) {
                options.dbPassword = std::string(option.substr(8));
            } else if (option == "--dbschema" && i + 1 < argc) {
                options.dbSchema = argv[++i];
            } else if (option.rfind("--dbschema=", 0) == 0) {
                options.dbSchema = std::string(option.substr(11));
            } else if (option == "--default-crs" && i + 1 < argc) {
                defaultCrs = std::string(argv[++i]);
            } else if (option.rfind("--default-crs=", 0) == 0) {
                defaultCrs = std::string(option.substr(14));
            } else if (option == "--backend" && i + 1 < argc) {
                backend = argv[++i];
            } else if (option.rfind("--backend=", 0) == 0) {
                backend = std::string(option.substr(10));
            } else if (option == "--create-postgis-extension") {
                options.createPostgisExtension = true;
            } else {
                std::fprintf(stderr, "%s: unknown option '%s'\n",
                             program.c_str(), argv[i]);
                std::fprintf(stderr, "Run '%s help' for usage.\n",
                             program.c_str());
                return kExitUnknownCommand;
            }
        }
        if (backend_ == BackendKind::None && backend != "postgres") {
            std::fprintf(stderr,
                         "error: this frontend requires --backend postgres "
                         "for create-schema\n");
            return 2;
        }
        if (defaultCrs.has_value()) {
            ili2db::mapping::CrsBinding binding;
            if (!parseCrsOption(*defaultCrs, binding)) {
                std::fprintf(stderr,
                             "error: --default-crs expects "
                             "AUTHORITY:code (e.g. EPSG:21781), got '%s'\n",
                             defaultCrs->c_str());
                return 2;
            }
            options.defaultCrs = binding;
        }
        if (options.dbPort <= 0 || options.dbPort > 65535) {
            std::fprintf(stderr, "error: invalid --dbport %d\n",
                         options.dbPort);
            return 2;
        }
        try {
            return runCreateSchema(models, options);
        } catch (const ili2db::Ili2dbError& error) {
            std::fprintf(stderr, "error: %s (%s)\n", error.what(),
                         ili2db::errorCodeName(error.code()));
            if (error.context().table) {
                std::fprintf(stderr, "  table: %s\n",
                             error.context().table->c_str());
            }
            if (error.context().column) {
                std::fprintf(stderr, "  column: %s\n",
                             error.context().column->c_str());
            }
            return 1;
        }
#endif
    }

    if (command == "import" || command == "--import") {
        if (backend_ == BackendKind::GeoPackage) {
#if !ILI2DB_ENABLE_GPKG
            std::fprintf(stderr,
                         "error: this build has no GeoPackage support "
                         "compiled in (build with "
                         "-DILI2DB_ENABLE_GPKG=ON)\n");
            return 2;
#else
            std::vector<std::string> models;
            std::string dbFile;
            std::optional<std::string> datasetName;
            std::optional<std::string> defaultCrs;
            std::string xtfPath;
            for (int i = 2; i < argc; ++i) {
                const std::string_view option = argv[i];
                if (option == "--model" && i + 1 < argc) {
                    models.emplace_back(argv[++i]);
                } else if (option.rfind("--model=", 0) == 0) {
                    models.emplace_back(option.substr(8));
                } else if (option == "--dbfile" && i + 1 < argc) {
                    dbFile = argv[++i];
                } else if (option.rfind("--dbfile=", 0) == 0) {
                    dbFile = std::string(option.substr(9));
                } else if (option == "--dataset" && i + 1 < argc) {
                    datasetName = std::string(argv[++i]);
                } else if (option.rfind("--dataset=", 0) == 0) {
                    datasetName = std::string(option.substr(10));
                } else if (option == "--default-crs" && i + 1 < argc) {
                    defaultCrs = std::string(argv[++i]);
                } else if (option.rfind("--default-crs=", 0) == 0) {
                    defaultCrs = std::string(option.substr(14));
                } else if (!option.empty() && option[0] == '-') {
                    std::fprintf(stderr, "%s: unknown option '%s'\n",
                                 program.c_str(), argv[i]);
                    std::fprintf(stderr, "Run '%s help' for usage.\n",
                                 program.c_str());
                    return kExitUnknownCommand;
                } else {
                    if (!xtfPath.empty()) {
                        std::fprintf(stderr,
                                     "error: exactly one XTF file is "
                                     "allowed\n");
                        return 2;
                    }
                    xtfPath = argv[i];
                }
            }
            std::optional<ili2db::mapping::CrsBinding> crs;
            if (defaultCrs.has_value()) {
                ili2db::mapping::CrsBinding binding;
                if (!parseCrsOption(*defaultCrs, binding)) {
                    std::fprintf(stderr,
                                 "error: --default-crs expects "
                                 "AUTHORITY:code, got '%s'\n",
                                 defaultCrs->c_str());
                    return 2;
                }
                crs = binding;
            }
            try {
                return runGpkgImport(models, dbFile, datasetName, xtfPath,
                                     crs);
            } catch (const ili2db::Ili2dbError& error) {
                std::fprintf(stderr, "error: %s (%s)\n", error.what(),
                             ili2db::errorCodeName(error.code()));
                return 1;
            }
#endif
        }
#if !ILI2DB_ENABLE_POSTGRES
        std::fprintf(stderr,
                     "error: this build has no PostgreSQL support compiled "
                     "in (build with -DILI2DB_ENABLE_POSTGRES=ON)\n");
        return 2;
#else
        std::vector<std::string> models;
        CreateSchemaCliOptions options;
        std::optional<std::string> defaultCrs;
        std::optional<std::string> datasetName;
        std::string backend;
        std::string xtfPath;
        for (int i = 2; i < argc; ++i) {
            const std::string_view option = argv[i];
            if (option == "--model" && i + 1 < argc) {
                models.emplace_back(argv[++i]);
            } else if (option.rfind("--model=", 0) == 0) {
                models.emplace_back(option.substr(8));
            } else if (option == "--dbhost" && i + 1 < argc) {
                options.dbHost = argv[++i];
            } else if (option.rfind("--dbhost=", 0) == 0) {
                options.dbHost = std::string(option.substr(9));
            } else if (option == "--dbport" && i + 1 < argc) {
                options.dbPort = std::atoi(argv[++i]);
            } else if (option.rfind("--dbport=", 0) == 0) {
                options.dbPort =
                    std::atoi(std::string(option.substr(9)).c_str());
            } else if (option == "--dbdatabase" && i + 1 < argc) {
                options.dbDatabase = argv[++i];
            } else if (option.rfind("--dbdatabase=", 0) == 0) {
                options.dbDatabase = std::string(option.substr(13));
            } else if (option == "--dbusr" && i + 1 < argc) {
                options.dbUser = argv[++i];
            } else if (option.rfind("--dbusr=", 0) == 0) {
                options.dbUser = std::string(option.substr(8));
            } else if (option == "--dbpwd" && i + 1 < argc) {
                options.dbPassword = argv[++i];
            } else if (option.rfind("--dbpwd=", 0) == 0) {
                options.dbPassword = std::string(option.substr(8));
            } else if (option == "--dbschema" && i + 1 < argc) {
                options.dbSchema = argv[++i];
            } else if (option.rfind("--dbschema=", 0) == 0) {
                options.dbSchema = std::string(option.substr(11));
            } else if (option == "--dataset" && i + 1 < argc) {
                datasetName = std::string(argv[++i]);
            } else if (option.rfind("--dataset=", 0) == 0) {
                datasetName = std::string(option.substr(10));
            } else if (option == "--default-crs" && i + 1 < argc) {
                defaultCrs = std::string(argv[++i]);
            } else if (option.rfind("--default-crs=", 0) == 0) {
                defaultCrs = std::string(option.substr(14));
            } else if (option == "--backend" && i + 1 < argc) {
                backend = argv[++i];
            } else if (option.rfind("--backend=", 0) == 0) {
                backend = std::string(option.substr(10));
            } else if (!option.empty() && option[0] == '-') {
                std::fprintf(stderr, "%s: unknown option '%s'\n",
                             program.c_str(), argv[i]);
                std::fprintf(stderr, "Run '%s help' for usage.\n",
                             program.c_str());
                return kExitUnknownCommand;
            } else {
                if (!xtfPath.empty()) {
                    std::fprintf(stderr,
                                 "error: exactly one XTF file is allowed, "
                                 "got '%s' and '%s'\n",
                                 xtfPath.c_str(), argv[i]);
                    return 2;
                }
                xtfPath = argv[i];
            }
        }
        if (backend_ == BackendKind::None && backend != "postgres") {
            std::fprintf(stderr,
                         "error: this frontend requires --backend postgres "
                         "for import\n");
            return 2;
        }
        if (defaultCrs.has_value()) {
            ili2db::mapping::CrsBinding binding;
            if (!parseCrsOption(*defaultCrs, binding)) {
                std::fprintf(stderr,
                             "error: --default-crs expects "
                             "AUTHORITY:code (e.g. EPSG:21781), got '%s'\n",
                             defaultCrs->c_str());
                return 2;
            }
            options.defaultCrs = binding;
        }
        try {
            return runImport(models, options, xtfPath, datasetName);
        } catch (const ili2db::Ili2dbError& error) {
            std::fprintf(stderr, "error: %s (%s)\n", error.what(),
                         ili2db::errorCodeName(error.code()));
            if (error.context().source) {
                std::fprintf(stderr, "  at %s:%llu:%llu\n",
                             error.context().source->c_str(),
                             static_cast<unsigned long long>(
                                 error.context().line.value_or(0)),
                             static_cast<unsigned long long>(
                                 error.context().columnNumber.value_or(0)));
            }
            if (error.context().iliTid) {
                std::fprintf(stderr, "  tid: %s\n",
                             error.context().iliTid->c_str());
            }
            if (error.context().basketId) {
                std::fprintf(stderr, "  basket: %s\n",
                             error.context().basketId->c_str());
            }
            if (error.context().table) {
                std::fprintf(stderr, "  table: %s\n",
                             error.context().table->c_str());
            }
            return 1;
        }
#endif
    }

    if (command == "export" || command == "--export") {
        if (backend_ == BackendKind::GeoPackage) {
            std::fprintf(stderr,
                         "error: GeoPackage export is implemented in "
                         "phase 9; create-schema and import are "
                         "available\n");
            return 2;
        }
#if !ILI2DB_ENABLE_POSTGRES
        std::fprintf(stderr,
                     "error: this build has no PostgreSQL support compiled "
                     "in (build with -DILI2DB_ENABLE_POSTGRES=ON)\n");
        return 2;
#else
        std::vector<std::string> models;
        CreateSchemaCliOptions options;
        std::optional<std::string> datasetName;
        std::string backend;
        std::string xtfPath;
        for (int i = 2; i < argc; ++i) {
            const std::string_view option = argv[i];
            if (option == "--model" && i + 1 < argc) {
                models.emplace_back(argv[++i]);
            } else if (option.rfind("--model=", 0) == 0) {
                models.emplace_back(option.substr(8));
            } else if (option == "--dbhost" && i + 1 < argc) {
                options.dbHost = argv[++i];
            } else if (option.rfind("--dbhost=", 0) == 0) {
                options.dbHost = std::string(option.substr(9));
            } else if (option == "--dbport" && i + 1 < argc) {
                options.dbPort = std::atoi(argv[++i]);
            } else if (option.rfind("--dbport=", 0) == 0) {
                options.dbPort =
                    std::atoi(std::string(option.substr(9)).c_str());
            } else if (option == "--dbdatabase" && i + 1 < argc) {
                options.dbDatabase = argv[++i];
            } else if (option.rfind("--dbdatabase=", 0) == 0) {
                options.dbDatabase = std::string(option.substr(13));
            } else if (option == "--dbusr" && i + 1 < argc) {
                options.dbUser = argv[++i];
            } else if (option.rfind("--dbusr=", 0) == 0) {
                options.dbUser = std::string(option.substr(8));
            } else if (option == "--dbpwd" && i + 1 < argc) {
                options.dbPassword = argv[++i];
            } else if (option.rfind("--dbpwd=", 0) == 0) {
                options.dbPassword = std::string(option.substr(8));
            } else if (option == "--dbschema" && i + 1 < argc) {
                options.dbSchema = argv[++i];
            } else if (option.rfind("--dbschema=", 0) == 0) {
                options.dbSchema = std::string(option.substr(11));
            } else if (option == "--dataset" && i + 1 < argc) {
                datasetName = std::string(argv[++i]);
            } else if (option.rfind("--dataset=", 0) == 0) {
                datasetName = std::string(option.substr(10));
            } else if (option == "--backend" && i + 1 < argc) {
                backend = argv[++i];
            } else if (option.rfind("--backend=", 0) == 0) {
                backend = std::string(option.substr(10));
            } else if (!option.empty() && option[0] == '-') {
                std::fprintf(stderr, "%s: unknown option '%s'\n",
                             program.c_str(), argv[i]);
                std::fprintf(stderr, "Run '%s help' for usage.\n",
                             program.c_str());
                return kExitUnknownCommand;
            } else {
                if (!xtfPath.empty()) {
                    std::fprintf(stderr,
                                 "error: exactly one output file is "
                                 "allowed, got '%s' and '%s'\n",
                                 xtfPath.c_str(), argv[i]);
                    return 2;
                }
                xtfPath = argv[i];
            }
        }
        if (backend_ == BackendKind::None && backend != "postgres") {
            std::fprintf(stderr,
                         "error: this frontend requires --backend postgres "
                         "for export\n");
            return 2;
        }
        try {
            return runExport(models, options, xtfPath, datasetName);
        } catch (const ili2db::Ili2dbError& error) {
            std::fprintf(stderr, "error: %s (%s)\n", error.what(),
                         ili2db::errorCodeName(error.code()));
            if (error.context().table) {
                std::fprintf(stderr, "  table: %s\n",
                             error.context().table->c_str());
            }
            return 1;
        }
#endif
    }

    std::fprintf(stderr, "%s: unknown command '%s'\n", program.c_str(),
                 command.c_str());
    std::fprintf(stderr, "Run '%s help' for usage.\n", program.c_str());
    return kExitUnknownCommand;
}

} // namespace ili2db
