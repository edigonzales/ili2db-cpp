#pragma once

// GpkgIdGenerator — deterministic SQL id allocation for GeoPackage. The
// counter starts above the maximum t_id of all object tables (one query
// at construction) and increments per call; re-imports into an existing
// GeoPackage therefore never collide (04 §8, MVP: simple and correct).

#include "ili2db/db/Connection.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/transfer/IdGenerator.h"

#include <cstdint>

namespace ili2db {
namespace gpkg {

class GpkgIdGenerator final : public transfer::IdGenerator {
public:
    GpkgIdGenerator(db::Connection& connection,
                    const mapping::MappingCatalog& catalog);

    std::int64_t nextId() override;

private:
    std::int64_t counter_ = 0;
};

} // namespace gpkg
} // namespace ili2db
