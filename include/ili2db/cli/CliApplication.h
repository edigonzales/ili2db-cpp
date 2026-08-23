#pragma once

// Shared CLI controller for the native frontends ili2pg/ili2gpkg and the
// optional unified developer frontend ili2db (02-architecture.md §12,
// 08-class-and-api-specification.md §69).
//
// Phase 0/1 commands: version, doctor, inspect-model, help. The backends
// themselves arrive in phase 5 (postgres) and phase 8 (geopackage); until
// then `doctor` reports that the backend support is not compiled in.

namespace ili2db {

enum class BackendKind {
    None,       // unified developer frontend
    Postgres,   // ili2pg
    GeoPackage  // ili2gpkg
};

class CliApplication final {
public:
    explicit CliApplication(BackendKind backend) : backend_(backend) {}

    /// Runs the CLI; returns the process exit code.
    int run(int argc, char** argv);

private:
    BackendKind backend_;
};

} // namespace ili2db
