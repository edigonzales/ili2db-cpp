#pragma once

// Local WKB↔IOM geometry codecs (phase 4, 04-transfer-import-export.md §24).
//
// The codecs are deliberately self-contained: no GEOS, no database access.
// Arc segments are preserved losslessly (SQL/MM curved WKB types); the
// encoder never strokes.
//
// WKB conventions (documented, golden-vector-tested):
//  - byte order NDR (little endian) on encode; NDR and XDR accepted on
//    decode
//  - 2D type codes 1..12 (ISO/SQL-MM), linear Z = 1000+type, curved Z =
//    3000+type (SQL/MM); the decoder also accepts EWKB (SRID/Z/M flags)
//    and the 2000/3000 offsets for linear types
//  - curved types: CircularString (8), CompoundCurve (9), CurvePolygon (10),
//    MultiCurve (11), MultiSurface (12)

#include "ili2db/core/Bytes.h"

#include "iox/IomObject.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ili2db {
namespace geometry {

/// Decoded WKB payload with dimension information.
struct WkbGeometry final {
    Bytes bytes;
    int dimension = 2;   // 2 or 3
    bool hasCurves = false;
    std::int32_t srid = -1;  // -1: no SRID flag
};

/// INTERLIS IOM → WKB: preserves arcs losslessly via the SQL/MM curved
/// types; never strokes.
class IomToWkbConverter final {
public:
    /// Converts an IOM geometry object (COORD, MULTICOORD, POLYLINE,
    /// MULTIPOLYLINE, SURFACE, AREA, MULTISURFACE, MULTIAREA) to WKB.
    WkbGeometry toWkb(const iox::IomObject& geometry,
                      std::size_t dimension) const;
};

/// WKB → INTERLIS IOM: linear and curved types, 2D/3D, NDR/XDR, ISO/EWKB.
/// Malformed input raises GeometryError.
class WkbToIomDecoder final {
public:
    iox::IomObject decode(const Bytes& wkb) const;
};

} // namespace geometry
} // namespace ili2db
