#pragma once

// PostGIS availability handling for schema creation
// (05-database-backends.md §5.3).

#include "ili2db/db/Connection.h"

#include <string_view>

namespace ili2db {
namespace postgres {

/// Returns the PostGIS version when available.
///
/// When PostGIS is missing and `allowCreateExtension` is true, attempts
/// `CREATE EXTENSION IF NOT EXISTS postgis` once and re-checks. Fails with
/// a clear DatabaseError otherwise (05-database-backends.md §5.3: check
/// availability and fail understandably instead of assuming privileges).
std::string ensurePostgis(db::Connection& connection,
                          bool allowCreateExtension = false);

/// Linked libpq client library version (PQlibVersion, e.g. 180006).
int libpqVersion() noexcept;

} // namespace postgres
} // namespace ili2db
