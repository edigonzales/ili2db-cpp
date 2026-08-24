#include "ili2db/postgres/PgIdGenerator.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"

#include <cstdint>
#include <variant>

namespace ili2db {
namespace postgres {

std::int64_t PgIdGenerator::nextId() {
    auto cursor = connection_.query(
        "SELECT nextval('t_ili2db_seq')", {});
    if (!cursor->next() || cursor->isNull(0)) {
        throw Ili2dbError(ErrorCode::DatabaseError,
                          "t_ili2db_seq returned no value");
    }
    const db::DbValue value = cursor->value(0);
    if (const auto* id = std::get_if<std::int64_t>(&value)) {
        return *id;
    }
    if (const auto* id = std::get_if<std::int32_t>(&value)) {
        return *id;
    }
    throw Ili2dbError(ErrorCode::DatabaseError,
                      "t_ili2db_seq returned a non-integer value");
}

} // namespace postgres
} // namespace ili2db
