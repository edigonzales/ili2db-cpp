#pragma once

// Shared CLI controller for the native frontends ili2pg/ili2gpkg and the
// optional unified developer frontend ili2db (02-architecture.md §12,
// 08-class-and-api-specification.md §69).
//
// Commands: version, doctor, inspect-model, inspect-mapping, create-schema
// (PostgreSQL backend since phase 5). The GeoPackage backend arrives in
// phase 8; until then `doctor`/`create-schema` report that it is not
// compiled in.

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
