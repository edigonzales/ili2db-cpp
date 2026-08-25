#pragma once

// GpkgGeometryBinder — encodes canonical GeometryValues as GeoPackageBinary
// blobs via the local codec (05 §6.4, 08 §I.63). No envelope computation in
// the MVP (flags = 0).

#include "ili2db/db/DbValue.h"
#include "ili2db/transfer/GeometryValueBinder.h"
#include "ili2db/transfer/ImportTypes.h"

namespace ili2db {
namespace gpkg {

class GpkgGeometryBinder final : public transfer::GeometryValueBinder {
public:
    db::DbValue bind(const transfer::GeometryValue& geometry) const override;
};

} // namespace gpkg
} // namespace ili2db
