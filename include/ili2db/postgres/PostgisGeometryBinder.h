#pragma once

// PostgisGeometryBinder — binds canonical GeometryValues to PostGIS
// (08 §H.58, 05 §5.5/§5.6). WKB (ISO/SQL-MM, arcs lossless) travels as a
// binary parameter; the insert expression fixes the mapped SRID. Geometry-
// specific PostGIS semantics stay here, never in the row encoders.

#include "ili2db/db/DbValue.h"
#include "ili2db/transfer/GeometryValueBinder.h"
#include "ili2db/transfer/ImportTypes.h"

#include <cstddef>
#include <string>

namespace ili2db {
namespace postgres {

class PostgisGeometryBinder final : public transfer::GeometryValueBinder {
public:
    db::DbValue bind(const transfer::GeometryValue& geometry) const override;

    /// SQL expression for one INSERT parameter, e.g.
    /// "ST_SetSRID(ST_GeomFromWKB($3), 21781)".
    std::string insertExpression(std::size_t parameterIndex,
                                 int srid) const;

    /// Inverse direction (export, phase 7).
    db::GeometryDbValue decode(const db::DbValue& value) const;
};

} // namespace postgres
} // namespace ili2db
