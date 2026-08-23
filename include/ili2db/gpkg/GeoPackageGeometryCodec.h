#pragma once

// GeoPackageBinary codec (05-database-backends.md §6.4): pure byte codec,
// no SQLite/database access (phase 4; the gpkg backend itself follows in
// phase 8).
//
// Layout (GeoPackage 1.3):
//   bytes 0-1  magic "GP"
//   byte  2    version (0)
//   byte  3    flags: bit 0 byte order (0 big/XDR, 1 little/NDR), bits 1-4
//              envelope indicator (1: [minx maxx miny maxy], 2: +Z,
//              3: +M, 4: +ZM)
//   byte  4    srs id (int32)
//   envelope (doubles per indicator)
//   WKB geometry
//
// Non-linear (curved) type codes are passed through as-is; the
// gpkg_extensions registration is backend work (phase 8), not codec work.

#include "ili2db/core/Bytes.h"

#include <cstdint>
#include <optional>

namespace ili2db {
namespace gpkg {

struct Envelope final {
    double minX = 0;
    double maxX = 0;
    double minY = 0;
    double maxY = 0;
    std::optional<double> minZ;
    std::optional<double> maxZ;
    std::optional<double> minM;
    std::optional<double> maxM;

    bool hasZ() const { return minZ.has_value() && maxZ.has_value(); }
    bool hasM() const { return minM.has_value() && maxM.has_value(); }
};

struct DecodedGeoPackageGeometry final {
    std::int32_t srsId = 0;
    bool empty = false;        // envelope indicator 0
    bool littleEndian = true;
    std::optional<Envelope> envelope;
    Bytes wkb;
};

class GeoPackageGeometryCodec final {
public:
    /// Encodes WKB into a GeoPackageBinary blob. The WKB byte order is
    /// preserved; no envelope is written unless provided (empty flag).
    Bytes encode(const Bytes& wkb, std::int32_t srsId,
                 const Envelope* envelope = nullptr) const;

    /// Decodes a GeoPackageBinary blob; strictly validates the header and
    /// the envelope layout. Malformed blobs raise GeometryError.
    DecodedGeoPackageGeometry decode(const Bytes& blob) const;
};

} // namespace gpkg
} // namespace ili2db
