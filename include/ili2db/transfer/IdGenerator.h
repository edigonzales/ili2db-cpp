#pragma once

// IdGenerator — backend-provided SQL id allocation (04 §8). MVP is simple
// and correct; batching/HiLo follows only after profiling (AGENTS.md §17).

#include <cstdint>

namespace ili2db {
namespace transfer {

class IdGenerator {
public:
    virtual ~IdGenerator() = default;
    virtual std::int64_t nextId() = 0;
};

} // namespace transfer
} // namespace ili2db
