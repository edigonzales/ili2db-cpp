#include "ili2db/gpkg/GpkgIdGenerator.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/Table.h"

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace ili2db {
namespace gpkg {

namespace {

[[noreturn]] void gpkgError(const std::string& message) {
    throw Ili2dbError(ErrorCode::DatabaseError, message);
}

} // namespace

GpkgIdGenerator::GpkgIdGenerator(db::Connection& connection,
                                 const mapping::MappingCatalog& catalog) {
    // One query over all object-table maxima (deterministic, safe for
    // re-imports).
    std::string sql;
    for (const mapping::TableMapping& table :
         catalog.relationalModel().tables()) {
        if (table.kind != mapping::TableKind::Object &&
            table.kind != mapping::TableKind::Association) {
            continue;
        }
        const auto internalId =
            table.systemColumn(mapping::SystemColumnKind::InternalId);
        if (!internalId.has_value()) {
            continue;
        }
        if (!sql.empty()) {
            sql += " UNION ALL ";
        }
        sql += "SELECT MAX(\"" + table.sqlName + "\".\"" +
               table.column(*internalId).sqlName + "\") AS id FROM \"" +
               table.sqlName + "\"";
    }
    if (!sql.empty()) {
        sql = "SELECT MAX(id) FROM (" + sql + ")";
        auto cursor = connection.query(sql, {});
        if (cursor->next() && !cursor->isNull(0)) {
            const db::DbValue value = cursor->value(0);
            if (const auto* id = std::get_if<std::int64_t>(&value)) {
                counter_ = *id;
            }
        }
    }
}

std::int64_t GpkgIdGenerator::nextId() {
    return ++counter_;
}

} // namespace gpkg
} // namespace ili2db
