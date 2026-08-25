#pragma once

// SqliteOptions — connection options for the GeoPackage/SQLite backend
// (08-class-and-api-specification.md §I.60).

#include <string>

namespace ili2db {
namespace gpkg {

struct SqliteOptions final {
    /// Path of the GeoPackage file; ":memory:" is supported for tests.
    std::string path;
    bool readOnly = false;
};

} // namespace gpkg
} // namespace ili2db
