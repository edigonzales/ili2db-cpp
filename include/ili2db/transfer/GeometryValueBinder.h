#pragma once

// GeometryValueBinder — backend-specific binding of the canonical
// GeometryValue (WKB + SRID) into a db::DbValue (04 §15, 05 §5.5/§6.4):
// PostgreSQL binds binary WKB through PostGIS functions, GeoPackage
// binds the GeoPackageBinary blob produced by the local codec. The row
// encoders stay backend-neutral.

#include "ili2db/db/DbValue.h"
#include "ili2db/transfer/ImportTypes.h"

namespace ili2db {
namespace transfer {

class GeometryValueBinder {
public:
    virtual ~GeometryValueBinder() = default;

    virtual db::DbValue bind(const GeometryValue& geometry) const = 0;
};

} // namespace transfer
} // namespace ili2db
