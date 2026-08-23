#include "ili2db/geometry/Wkb.h"

#include "ili2db/core/Error.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <utility>

namespace ili2db {
namespace geometry {

namespace {

using iox::IomName;
using iox::IomObject;

[[noreturn]] void geometryError(const std::string& message) {
    ErrorContext context;
    throw Ili2dbError(ErrorCode::GeometryError, message,
                      std::move(context));
}

std::string formatNumber(double value) {
    char buffer[64];
    const auto [ptr, error] =
        std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (error != std::errc{}) {
        geometryError("cannot format coordinate value");
    }
    return std::string(buffer, ptr);
}

struct Coordinate3D final {
    double x = 0;
    double y = 0;
    std::optional<double> z;
};

/// A decoded line/curve: entries preserve the segment order; arc entries
/// carry the end point plus the on-arc control point (lossless).
struct DecodedLine final {
    struct Entry final {
        bool arc = false;
        Coordinate3D point;    // coordinate or arc end point
        Coordinate3D control;  // arc control point
    };
    std::vector<Entry> entries;
};

IomObject makeCoordinate(double x, double y, const std::optional<double>& z) {
    IomObject coordinate(IomName("COORD"));
    coordinate.setPrimitive(IomName("C1"), formatNumber(x));
    coordinate.setPrimitive(IomName("C2"), formatNumber(y));
    if (z) {
        coordinate.setPrimitive(IomName("C3"), formatNumber(*z));
    }
    return coordinate;
}

IomObject makeArc(const Coordinate3D& control, const Coordinate3D& end) {
    IomObject arc(IomName("ARC"));
    arc.setPrimitive(IomName("A1"), formatNumber(control.x));
    arc.setPrimitive(IomName("A2"), formatNumber(control.y));
    if (control.z) {
        arc.setPrimitive(IomName("A3"), formatNumber(*control.z));
    }
    arc.setPrimitive(IomName("C1"), formatNumber(end.x));
    arc.setPrimitive(IomName("C2"), formatNumber(end.y));
    if (end.z) {
        arc.setPrimitive(IomName("C3"), formatNumber(*end.z));
    }
    return arc;
}

// ---------------------------------------------------------------------------
// WKB reader (NDR/XDR, ISO/EWKB)
// ---------------------------------------------------------------------------
class WkbReader final {
public:
    WkbReader(const Bytes& bytes, bool littleEndian)
        : bytes_(bytes), littleEndian_(littleEndian) {}

    std::uint8_t readByte() {
        require(1);
        return bytes_[offset_++];
    }

    std::uint32_t readUInt32() {
        require(4);
        std::uint32_t value = 0;
        if (littleEndian_) {
            for (int i = 0; i < 4; ++i) {
                value |= static_cast<std::uint32_t>(bytes_[offset_ + i])
                         << (8 * i);
            }
        } else {
            for (int i = 0; i < 4; ++i) {
                value |= static_cast<std::uint32_t>(bytes_[offset_ + i])
                         << (8 * (3 - i));
            }
        }
        offset_ += 4;
        return value;
    }

    double readDouble() {
        require(8);
        std::uint64_t bits = 0;
        if (littleEndian_) {
            for (int i = 0; i < 8; ++i) {
                bits |= static_cast<std::uint64_t>(bytes_[offset_ + i])
                        << (8 * i);
            }
        } else {
            for (int i = 0; i < 8; ++i) {
                bits |= static_cast<std::uint64_t>(bytes_[offset_ + i])
                        << (8 * (7 - i));
            }
        }
        offset_ += 8;
        double value = 0;
        static_assert(sizeof(bits) == sizeof(value), "double is 8 bytes");
        std::memcpy(&value, &bits, sizeof(bits));
        return value;
    }

    bool done() const { return offset_ >= bytes_.size(); }

    std::size_t offset() const { return offset_; }

    bool byteOrder() const { return littleEndian_; }

    void setByteOrder(bool littleEndian) { littleEndian_ = littleEndian; }

private:
    void require(std::size_t count) {
        if (offset_ + count > bytes_.size()) {
            geometryError("truncated WKB geometry");
        }
    }

    const Bytes& bytes_;
    bool littleEndian_ = true;
    std::size_t offset_ = 1;  // skip the byte-order byte
};

/// Removes COORD entries that duplicate the previous endpoint (children
/// of a CompoundCurve share their junction points).
void dedupeEntries(DecodedLine& line) {
    DecodedLine cleaned;
    const auto close = [](const Coordinate3D& left,
                          const Coordinate3D& right) {
        return std::abs(left.x - right.x) < 1e-12 &&
               std::abs(left.y - right.y) < 1e-12;
    };
    for (const auto& entry : line.entries) {
        if (cleaned.entries.empty()) {
            cleaned.entries.push_back(entry);
            continue;
        }
        const auto& previous = cleaned.entries.back();
        if (!entry.arc && !previous.arc &&
            close(previous.point, entry.point)) {
            continue;
        }
        if (!entry.arc && previous.arc &&
            close(previous.point, entry.point)) {
            continue;
        }
        cleaned.entries.push_back(entry);
    }
    line.entries = std::move(cleaned.entries);
}

IomObject makePolyline(const DecodedLine& line) {
    IomObject polyline(IomName("POLYLINE"));
    IomObject sequence(IomName("sequence"));
    for (const auto& entry : line.entries) {
        if (!entry.arc) {
            sequence.appendObject(
                IomName("segment"),
                makeCoordinate(entry.point.x, entry.point.y, entry.point.z));
        } else {
            sequence.appendObject(IomName("segment"),
                                  makeArc(entry.control, entry.point));
        }
    }
    polyline.appendObject(IomName("sequence"), std::move(sequence));
    return polyline;
}

IomObject makeBoundary(const DecodedLine& ring) {
    IomObject boundary(IomName("boundary"));
    boundary.appendObject(IomName("polyline"), makePolyline(ring));
    return boundary;
}

IomObject makeSurface(const DecodedLine& shell,
                      const std::vector<DecodedLine>& holes) {
    IomObject surface(IomName("SURFACE"));
    surface.appendObject(IomName("boundary"), makeBoundary(shell));
    for (const DecodedLine& hole : holes) {
        surface.appendObject(IomName("interior"), makeBoundary(hole));
    }
    return surface;
}

} // namespace

// ---------------------------------------------------------------------------
// Decoder
// ---------------------------------------------------------------------------
iox::IomObject WkbToIomDecoder::decode(const Bytes& wkb) const {
    if (wkb.size() < 5) {
        geometryError("WKB geometry too short");
    }
    const bool littleEndian = wkb[0] == 1U;
    if (wkb[0] != 1U && wkb[0] != 0U) {
        geometryError("invalid WKB byte order mark");
    }
    WkbReader reader(wkb, littleEndian);
    std::uint32_t typeCode = reader.readUInt32();

    // EWKB flags.
    int dimension = 2;
    if (typeCode & 0x20000000U) {
        typeCode &= 0x0FFFFFFFU;  // drop SRID/EWKB marker bits
        (void)reader.readUInt32();  // SRID
    }
    if (typeCode & 0x80000000U) {
        dimension = 3;  // EWKB Z
    }
    if (typeCode & 0x40000000U) {
        typeCode &= 0xBFFFFFFFU;  // EWKB M: ignore
    }

    // ISO dimension offsets.
    if (typeCode >= 3000U && typeCode < 4000U) {
        dimension = 3;
        typeCode -= 3000U;
    } else if (typeCode >= 2000U && typeCode < 3000U) {
        typeCode -= 2000U;
    } else if (typeCode >= 1000U && typeCode < 2000U) {
        dimension = 3;
        typeCode -= 1000U;
    }

    if (typeCode < 1U || typeCode > 12U || typeCode == 7U) {
        geometryError("unsupported WKB geometry type " +
                      std::to_string(typeCode));
    }

    const auto readCoordinate = [&]() {
        Coordinate3D coordinate;
        coordinate.x = reader.readDouble();
        coordinate.y = reader.readDouble();
        if (dimension == 3) {
            coordinate.z = reader.readDouble();
        }
        return coordinate;
    };

    const auto readPointSequence = [&]() {
        std::vector<Coordinate3D> points;
        const std::uint32_t count = reader.readUInt32();
        for (std::uint32_t i = 0; i < count; ++i) {
            points.push_back(readCoordinate());
        }
        return points;
    };

    // Reads a line/curve body (points) into a DecodedLine.
    const auto lineFromPoints = [&](std::vector<Coordinate3D> points) {
        DecodedLine line;
        for (const Coordinate3D& point : points) {
            line.entries.push_back({false, point, {}});
        }
        return line;
    };

    const auto circularFromPoints = [&](std::vector<Coordinate3D> points) {
        DecodedLine line;
        if (points.size() < 3 || points.size() % 2 == 0) {
            geometryError("invalid CircularString point count");
        }
        // The INTERLIS convention requires a leading COORD before ARC
        // segments; emit the arc start as an explicit coordinate.
        line.entries.push_back({false, points[0], {}});
        for (std::size_t i = 1; i + 1 < points.size(); i += 2) {
            line.entries.push_back({true, points[i + 1], points[i]});
        }
        return line;
    };

    // Enters a nested geometry section (own byte order byte).
    const auto enterChild = [&]() {
        const bool previous = reader.byteOrder();
        const bool childOrder = reader.readByte() == 0U ? false : true;
        if (childOrder != previous) {
            reader.setByteOrder(childOrder);
        }
        return previous;
    };
    const auto leaveChild = [&](bool previous) {
        reader.setByteOrder(previous);
    };

    // Recursive decode of a line/curve value (type 2 or 8 or 9) at the
    // current reader position (after the byte order byte).
    std::function<DecodedLine()> readCurve = [&]() -> DecodedLine {
        const bool previous = enterChild();
        const std::uint32_t memberType = reader.readUInt32();
        DecodedLine result;
        if (memberType == 2U) {
            result = lineFromPoints(readPointSequence());
        } else if (memberType == 8U) {
            result = circularFromPoints(readPointSequence());
        } else if (memberType == 9U) {
            const std::uint32_t count = reader.readUInt32();
            if (count == 0U) {
                geometryError("empty CompoundCurve");
            }
            for (std::uint32_t i = 0; i < count; ++i) {
                DecodedLine child = readCurve();
                for (auto& entry : child.entries) {
                    result.entries.push_back(std::move(entry));
                }
            }
            dedupeEntries(result);
        } else {
            geometryError("unexpected curve member type " +
                          std::to_string(memberType));
        }
        leaveChild(previous);
        return result;
    };

    // Linear polygon ring: [count][points], no type word.
    const auto readLinearRing = [&]() {
        return lineFromPoints(readPointSequence());
    };
    // Curved ring (CurvePolygon): type word with own byte order byte.
    const auto readCurvedRing = [&]() {
        const bool previous = enterChild();
        const std::uint32_t memberType = reader.readUInt32();
        DecodedLine result;
        if (memberType == 2U) {
            result = lineFromPoints(readPointSequence());
        } else if (memberType == 8U) {
            result = circularFromPoints(readPointSequence());
        } else if (memberType == 9U) {
            const std::uint32_t count = reader.readUInt32();
            for (std::uint32_t i = 0; i < count; ++i) {
                DecodedLine child = readCurve();
                for (auto& entry : child.entries) {
                    result.entries.push_back(std::move(entry));
                }
            }
            dedupeEntries(result);
        } else {
            geometryError("unsupported ring member type " +
                          std::to_string(memberType));
        }
        leaveChild(previous);
        return result;
    };

    switch (typeCode) {
    case 1U: {  // Point
        const Coordinate3D point = readCoordinate();
        return makeCoordinate(point.x, point.y, point.z);
    }
    case 2U: {  // LineString
        return makePolyline(lineFromPoints(readPointSequence()));
    }
    case 3U: {  // Polygon (linear rings without type words)
        const std::uint32_t ringCount = reader.readUInt32();
        if (ringCount == 0U) {
            return makeSurface({}, {});
        }
        DecodedLine shell = readLinearRing();
        std::vector<DecodedLine> holes;
        for (std::uint32_t i = 1; i < ringCount; ++i) {
            holes.push_back(readLinearRing());
        }
        return makeSurface(shell, holes);
    }
    case 10U: {  // CurvePolygon (curved rings with type words)
        const std::uint32_t ringCount = reader.readUInt32();
        if (ringCount == 0U) {
            return makeSurface({}, {});
        }
        DecodedLine shell = readCurvedRing();
        std::vector<DecodedLine> holes;
        for (std::uint32_t i = 1; i < ringCount; ++i) {
            holes.push_back(readCurvedRing());
        }
        return makeSurface(shell, holes);
    }
    case 4U: {  // MultiPoint
        IomObject multi(IomName("MULTICOORD"));
        const std::uint32_t count = reader.readUInt32();
        for (std::uint32_t i = 0; i < count; ++i) {
            const bool previous = enterChild();
            const std::uint32_t memberType = reader.readUInt32();
            if (memberType != 1U) {
                geometryError("unexpected MULTIPOINT member type");
            }
            const Coordinate3D point = readCoordinate();
            multi.appendObject(IomName("coord"),
                               makeCoordinate(point.x, point.y, point.z));
            leaveChild(previous);
        }
        return multi;
    }
    case 5U:
    case 11U: {  // MultiLineString / MultiCurve
        IomObject multi(IomName("MULTIPOLYLINE"));
        const std::uint32_t count = reader.readUInt32();
        for (std::uint32_t i = 0; i < count; ++i) {
            multi.appendObject(IomName("polyline"), makePolyline(readCurve()));
        }
        return multi;
    }
    case 6U:
    case 12U: {  // MultiPolygon / MultiSurface
        IomObject multi(IomName("MULTISURFACE"));
        const std::uint32_t count = reader.readUInt32();
        for (std::uint32_t i = 0; i < count; ++i) {
            const bool previous = enterChild();
            const std::uint32_t memberType = reader.readUInt32();
            if (memberType != 3U && memberType != 10U) {
                geometryError("unexpected MULTISURFACE member type");
            }
            const std::uint32_t ringCount = reader.readUInt32();
            if (ringCount == 0U) {
                multi.appendObject(IomName("surface"), makeSurface({}, {}));
                leaveChild(previous);
                continue;
            }
            DecodedLine shell = memberType == 3U ? readLinearRing()
                                                 : readCurvedRing();
            std::vector<DecodedLine> holes;
            for (std::uint32_t ring = 1; ring < ringCount; ++ring) {
                holes.push_back(memberType == 3U ? readLinearRing()
                                                 : readCurvedRing());
            }
            multi.appendObject(IomName("surface"), makeSurface(shell, holes));
            leaveChild(previous);
        }
        return multi;
    }
    case 8U: {  // CircularString (top level)
        return makePolyline(circularFromPoints(readPointSequence()));
    }
    case 9U: {  // CompoundCurve (top level)
        const std::uint32_t count = reader.readUInt32();
        DecodedLine line;
        for (std::uint32_t i = 0; i < count; ++i) {
            DecodedLine child = readCurve();
            for (auto& entry : child.entries) {
                line.entries.push_back(std::move(entry));
            }
        }
        dedupeEntries(line);
        return makePolyline(line);
    }
    default:
        geometryError("unsupported WKB geometry type " +
                      std::to_string(typeCode));
    }
}

} // namespace geometry
} // namespace ili2db
