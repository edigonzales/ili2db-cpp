#pragma once

// GeometryBridge — IOM geometry <-> canonical internal GeometryValue
// (04 §15, 08 §G.49). Lossless for arcs: IOM->WKB uses the local SQL/MM
// codec from phase 4 (never iox stroking); WKB->IOM uses the local
// decoder. No GEOS, no database access, no GeoPackage header logic.

#include "ili2db/transfer/ImportTypes.h"

#include "ili2db/mapping/PropertyMapping.h"

namespace iox {
class IomObject;
}

namespace ili2db {
namespace transfer {

class GeometryBridge final {
public:
    GeometryValue toDatabaseGeometry(
        const iox::IomObject& geometry,
        const mapping::GeometryMapping& mapping) const;

    iox::IomObject toIomGeometry(
        const db::GeometryDbValue& value,
        const mapping::GeometryMapping& mapping) const;
};

} // namespace transfer
} // namespace ili2db
