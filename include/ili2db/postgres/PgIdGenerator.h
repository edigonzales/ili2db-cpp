#pragma once

// PgIdGenerator — allocates SQL ids from the schema-wide Java-compatible
// sequence t_ili2db_seq (04 §8, ADR-0003). Simple per-call nextval; block
// allocation follows only after profiling (AGENTS.md §17).

#include "ili2db/db/Connection.h"
#include "ili2db/transfer/IdGenerator.h"

namespace ili2db {
namespace postgres {

class PgIdGenerator final : public transfer::IdGenerator {
public:
    explicit PgIdGenerator(db::Connection& connection)
        : connection_(connection) {}

    std::int64_t nextId() override;

private:
    db::Connection& connection_;
};

} // namespace postgres
} // namespace ili2db
