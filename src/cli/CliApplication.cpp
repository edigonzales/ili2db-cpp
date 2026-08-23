#include "ili2db/cli/CliApplication.h"

#include "ili2db/core/Config.h"
#include "ili2db/core/DependencyInfo.h"
#include "ili2db/core/Version.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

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
                 "%s %s - ili2db-cpp INTERLIS-2 transfer (phase 0)\n"
                 "\n"
                 "Commands:\n"
                 "  version    Print version information of this program and "
                 "its dependencies\n"
                 "  doctor     Report build, dependency and backend status\n"
                 "  help       Show this help\n",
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

    std::fprintf(stderr, "%s: unknown command '%s'\n", program.c_str(),
                 command.c_str());
    std::fprintf(stderr, "Run '%s help' for usage.\n", program.c_str());
    return kExitUnknownCommand;
}

} // namespace ili2db
