#pragma once

// PgSchemaInspector — reads the actually created PostgreSQL schema state
// (08-class-and-api-specification.md §H.59, 05-database-backends.md §13).

#include "ili2db/db/SchemaInspector.h"

#include <string_view>

namespace ili2db {
namespace postgres {

class PgSchemaInspector final : public db::SchemaInspector {
public:
    db::IntrospectedSchema inspect(db::Connection& connection,
                                   std::string_view schema) const override;
};

} // namespace postgres
} // namespace ili2db
