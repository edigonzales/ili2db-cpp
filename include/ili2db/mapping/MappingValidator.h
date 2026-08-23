#pragma once

// MappingValidator — invariant checks of the relational IR
// (03-object-relational-mapping.md §19, 08-class-and-api-specification.md §C.27).
//
// An invariant-violating mapping must never reach the DDL generator or the
// transfer runtime. Violations throw MappingInvariantViolation.

#include "ili2db/mapping/RelationalModel.h"

namespace ili2db {
namespace mapping {

class MappingValidator final {
public:
    void validate(const RelationalModel& model) const;
};

} // namespace mapping
} // namespace ili2db
