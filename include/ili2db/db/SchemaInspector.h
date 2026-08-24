#pragma once

// Backend-independent introspection result
// (05-database-backends.md §13). SchemaInspector implementations read the
// actually created database state so integration tests never compare DDL
// strings only (12-local-cli-and-docker-development.md §5.2).

#include "ili2db/db/Connection.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ili2db {
namespace db {

struct IntrospectedColumn final {
    std::string name;
    /// Backend type name as reported by the catalog, e.g. "bigint",
    /// "character varying(100)" or "geometry(Point,2056)".
    std::string dataType;
    bool nullable = true;
    bool primaryKey = false;
    std::optional<std::string> defaultValue;
};

struct IntrospectedForeignKey final {
    std::string name;
    std::vector<std::string> columns;
    std::string referencedTable;
    std::vector<std::string> referencedColumns;
};

struct IntrospectedIndex final {
    std::string name;
    std::vector<std::string> columns;
    bool unique = false;
    /// Access method as reported by the backend, e.g. "btree", "gist".
    std::string method;
};

struct IntrospectedConstraint final {
    std::string name;
    /// "unique" or "check".
    std::string kind;
    std::string definition;
};

struct IntrospectedGeometryColumn final {
    std::string table;
    std::string column;
    /// PostGIS type string, e.g. "POINT", "COMPOUNDCURVE".
    std::string type;
    int coordinateDimension = 2;
    int srid = 0;
};

struct IntrospectedTable final {
    std::string name;
    std::vector<IntrospectedColumn> columns;
    std::vector<IntrospectedForeignKey> foreignKeys;
    std::vector<IntrospectedIndex> indexes;
    std::vector<IntrospectedConstraint> constraints;
    std::vector<IntrospectedGeometryColumn> geometryColumns;
};

struct IntrospectedSchema final {
    std::string name;
    std::vector<IntrospectedTable> tables;
    std::vector<std::string> sequences;
};

class SchemaInspector {
public:
    virtual ~SchemaInspector() = default;

    virtual IntrospectedSchema inspect(db::Connection& connection,
                                       std::string_view schema) const = 0;
};

} // namespace db
} // namespace ili2db
