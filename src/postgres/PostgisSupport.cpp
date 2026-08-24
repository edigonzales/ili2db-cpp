#include "ili2db/postgres/PostgisSupport.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"

#include <libpq-fe.h>

#include <string>
#include <utility>
#include <variant>

namespace ili2db {
namespace postgres {

namespace {

bool tryPostgisVersion(db::Connection& connection, std::string& version) {
    try {
        auto cursor = connection.query("SELECT postgis_version()", {});
        if (cursor->next() && !cursor->isNull(0)) {
            const db::DbValue value = cursor->value(0);
            if (const auto* text = std::get_if<std::string>(&value)) {
                version = *text;
                return !version.empty();
            }
        }
    } catch (const Ili2dbError& error) {
        if (error.code() != ErrorCode::DatabaseError) {
            throw;
        }
        // Function not found: PostGIS not installed in this database.
    }
    return false;
}

} // namespace

std::string ensurePostgis(db::Connection& connection,
                          bool allowCreateExtension) {
    std::string version;
    if (tryPostgisVersion(connection, version)) {
        return version;
    }

    if (!allowCreateExtension) {
        throw Ili2dbError(
            ErrorCode::DatabaseError,
            "PostGIS is required for geometry support but is not available "
            "in this database; install PostGIS or run with the "
            "--create-postgis-extension option when the database user has "
            "the required privileges");
    }

    connection.execute("CREATE EXTENSION IF NOT EXISTS postgis");
    if (!tryPostgisVersion(connection, version)) {
        throw Ili2dbError(
            ErrorCode::DatabaseError,
            "PostGIS is still not available after CREATE EXTENSION postgis");
    }
    return version;
}

int libpqVersion() noexcept { return PQlibVersion(); }

} // namespace postgres
} // namespace ili2db
