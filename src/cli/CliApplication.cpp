#include "ili2db/cli/CliApplication.h"

#include "ili2db/core/Config.h"
#include "ili2db/core/DependencyInfo.h"
#include "ili2db/core/Error.h"
#include "ili2db/core/Version.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/model/ModelInspection.h"
#include "ili2db/model/ModelView.h"

#include "ilic/Compiler.h"
#include "ilic/ModelCompilation.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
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
        std::fputs("flag enabled; implementation planned for phase 5\n", out);
#else
        std::fputs("not compiled in this build (implementation planned for "
                   "phase 5; build with -DILI2DB_ENABLE_POSTGRES=ON)\n",
                   out);
#endif
        std::fputs("  postgis connection: skipped (backend not compiled)\n",
                   out);
    } else if (kind == BackendKind::GeoPackage) {
        std::fputs("  geopackage backend: ", out);
#if ILI2DB_ENABLE_GPKG
        std::fputs("flag enabled; implementation planned for phase 8\n", out);
#else
        std::fputs("not compiled in this build (implementation planned for "
                   "phase 8; build with -DILI2DB_ENABLE_GPKG=ON)\n",
                   out);
#endif
        std::fputs("  gpkg file access: skipped (backend not compiled)\n", out);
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
                 "%s %s - ili2db-cpp INTERLIS-2 transfer (phase 2)\n"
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
                 "                  Backend capabilities (default: postgres)\n",
                 program.c_str(), program.c_str(), ili2db::version());

    const char* backendNote = "";
    if (backend == BackendKind::Postgres) {
        backendNote =
            "\nBackend note: PostgreSQL/PostGIS support is not compiled in "
            "this build yet (planned for phase 5).";
    } else if (backend == BackendKind::GeoPackage) {
        backendNote =
            "\nBackend note: GeoPackage/SQLite support is not compiled in "
            "this build yet (planned for phase 8).";
    } else {
        backendNote =
            "\nBackend note: neither backend is compiled in this build yet "
            "(postgres: phase 5, geopackage: phase 8).";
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

} // namespace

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

    std::fprintf(stderr, "%s: unknown command '%s'\n", program.c_str(),
                 command.c_str());
    std::fprintf(stderr, "Run '%s help' for usage.\n", program.c_str());
    return kExitUnknownCommand;
}

} // namespace ili2db
