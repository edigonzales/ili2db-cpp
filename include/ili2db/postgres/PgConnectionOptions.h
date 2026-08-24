#pragma once

// Connection options for the PostgreSQL backend
// (08-class-and-api-specification.md §H.56, 05-database-backends.md §5.2).
//
// Passwords must never be logged (AGENTS.md §13). If no password is set the
// driver falls back to libpq's standard mechanisms (PGPASSWORD, .pgpass).

#include <cstdint>
#include <optional>
#include <string>

namespace ili2db {
namespace postgres {

struct PgConnectionOptions final {
    std::string host = "localhost";
    std::uint16_t port = 5432;
    std::string database;
    std::string user;
    /// Explicit password; prefer environment/PG mechanisms in production.
    std::string password;
    /// libpq sslmode value (disable, allow, prefer, require, ...).
    std::optional<std::string> sslMode;
    /// Target schema for schema-scoped work (create-schema, introspection).
    std::optional<std::string> schema;
    /// Seconds; 0 = no application timeout.
    int connectTimeoutSeconds = 10;
};

} // namespace postgres
} // namespace ili2db
