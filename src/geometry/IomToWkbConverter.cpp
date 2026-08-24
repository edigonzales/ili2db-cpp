#include "ili2db/geometry/Wkb.h"

#include "ili2db/core/Error.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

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

struct Coordinate final {
    double x = 0;
    double y = 0;
    std::optional<double> z;
};

// ---------------------------------------------------------------------------
// IOM reading helpers (mirror of the iox::geometry IOM model)
// ---------------------------------------------------------------------------
std::optional<IomObject> objectNamed(const IomObject& object,
                                     std::string_view name,
                                     std::size_t index = 0) {
    if (object.hasAttribute(name)) {
        return object.object(name, index);
    }
    std::string upper(name);
    for (char& character : upper) {
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    if (object.hasAttribute(upper)) {
        return object.object(upper, index);
    }
    return std::nullopt;
}

std::size_t countNamed(const IomObject& object, std::string_view name) {
    if (object.hasAttribute(name)) {
        return object.valueCount(name);
    }
    std::string upper(name);
    for (char& character : upper) {
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    if (object.hasAttribute(upper)) {
        return object.valueCount(upper);
    }
    return 0;
}

double parseNumber(const IomObject& object, std::string_view name,
                   bool required = false) {
    const auto value = object.primitive(name);
    if (!value) {
        if (required) {
            geometryError("IOM coordinate attribute missing: " +
                          std::string(name));
        }
        return 0.0;
    }
    // NOTE: std::from_chars for floating point is not available on Apple
    // libc++, so coordinates are parsed via std::strtod with strict
    // full-string validation.
    std::string text(*value);
    if (text.empty()) {
        geometryError("IOM coordinate value is empty: " + std::string(name));
    }
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (errno == ERANGE || end != text.c_str() + text.size() ||
        *end != '\0') {
        geometryError("IOM coordinate value is not numeric: " + text);
    }
    return parsed;
}

void requireTag(const IomObject& object,
                std::initializer_list<std::string_view> tags) {
    const std::string_view actual = object.tag().interlisName();
    for (const std::string_view tag : tags) {
        if (actual == tag) {
            return;
        }
    }
    std::string upper(actual);
    for (char& character : upper) {
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    for (const std::string_view tag : tags) {
        if (upper == tag) {
            return;
        }
    }
    geometryError("Unexpected IOM geometry tag: " + std::string(actual));
}

Coordinate parseCoordinate(const IomObject& object, std::size_t dimension) {
    requireTag(object, {"COORD"});
    Coordinate result;
    result.x = parseNumber(object, "C1", true);
    result.y = parseNumber(object, "C2", true);
    if (dimension == 3) {
        result.z = parseNumber(object, "C3", true);
    }
    return result;
}

std::uint32_t zOffset(std::size_t dimension, std::uint32_t baseType) {
    if (dimension != 3) {
        return baseType;
    }
    // SQL/MM convention: curved types use the 3000 offset, linear ISO
    // types the 1000 offset.
    return baseType >= 8 ? 3000U + baseType : 1000U + baseType;
}

// ---------------------------------------------------------------------------
// WKB writer (NDR, lossless curved)
// ---------------------------------------------------------------------------
class WkbWriter final {
public:
    WkbWriter(std::size_t dimension, std::uint32_t type)
        : dimension_(dimension) {
        bytes_.push_back(1U);  // NDR
        appendUInt32(type);
    }

    void appendUInt32(std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) {
            bytes_.push_back(
                static_cast<std::uint8_t>((value >> shift) & 0xffU));
        }
    }

    void appendDouble(double value) {
        std::uint64_t bits = 0;
        static_assert(sizeof(bits) == sizeof(value), "double is 8 bytes");
        std::memcpy(&bits, &value, sizeof(bits));
        for (int shift = 0; shift < 64; shift += 8) {
            bytes_.push_back(
                static_cast<std::uint8_t>((bits >> shift) & 0xffU));
        }
    }

    void appendCoordinate(const Coordinate& coordinate) {
        appendDouble(coordinate.x);
        appendDouble(coordinate.y);
        if (dimension_ == 3) {
            if (!coordinate.z) {
                geometryError("3D WKB coordinate is missing C3");
            }
            appendDouble(*coordinate.z);
        }
    }

    void appendLineBody(const std::vector<Coordinate>& line) {
        for (const Coordinate& coordinate : line) {
            appendCoordinate(coordinate);
        }
    }

    void appendRaw(const std::vector<std::uint8_t>& raw) {
        bytes_.insert(bytes_.end(), raw.begin(), raw.end());
    }

    std::vector<std::uint8_t> take() { return std::move(bytes_); }

    std::size_t dimension_ = 2;

private:
    std::vector<std::uint8_t> bytes_;
};

// IOM → internal line model: segments are straight runs (COORD) and arcs.
struct Segment final {
    bool arc = false;
    std::vector<Coordinate> coords;  // arcs: [start, control, end]
};

struct ParsedLine final {
    std::vector<Segment> segments;
};

ParsedLine parsePolylineSegments(const IomObject& object,
                                 std::size_t dimension) {
    requireTag(object, {"POLYLINE"});
    const auto sequence = objectNamed(object, "sequence");
    if (!sequence || countNamed(object, "sequence") != 1U) {
        geometryError("POLYLINE requires exactly one sequence");
    }
    ParsedLine result;
    Coordinate previous;
    bool hasPrevious = false;
    const std::size_t count = countNamed(*sequence, "segment");
    for (std::size_t index = 0; index < count; ++index) {
        const auto segment = objectNamed(*sequence, "segment", index);
        if (!segment) {
            geometryError("POLYLINE segment is not an object");
        }
        std::string tag = segment->tag().interlisName();
        for (char& character : tag) {
            if (character >= 'a' && character <= 'z') {
                character = static_cast<char>(character - 'a' + 'A');
            }
        }
        if (tag == "COORD") {
            const Coordinate current =
                parseCoordinate(*segment, dimension);
            if (hasPrevious &&
                std::abs(previous.x - current.x) < 1e-12 &&
                std::abs(previous.y - current.y) < 1e-12) {
                continue;  // duplicate point
            }
            if (!result.segments.empty() && !result.segments.back().arc) {
                result.segments.back().coords.push_back(current);
            } else {
                Segment straight;
                if (hasPrevious) {
                    straight.coords.push_back(previous);
                }
                straight.coords.push_back(current);
                result.segments.push_back(std::move(straight));
            }
            previous = current;
            hasPrevious = true;
        } else if (tag == "ARC") {
            if (!hasPrevious) {
                geometryError("POLYLINE ARC requires a preceding COORD");
            }
            Segment arc;
            arc.arc = true;
            arc.coords.push_back(previous);
            arc.coords.push_back(
                {parseNumber(*segment, "A1", true),
                 parseNumber(*segment, "A2", true),
                 dimension == 3
                     ? std::optional<double>(
                           parseNumber(*segment, "A3", true))
                     : std::nullopt});
            const Coordinate end{parseNumber(*segment, "C1", true),
                                 parseNumber(*segment, "C2", true),
                                 dimension == 3
                                     ? std::optional<double>(
                                           parseNumber(*segment, "C3",
                                                       true))
                                     : std::nullopt};
            arc.coords.push_back(end);
            result.segments.push_back(std::move(arc));
            previous = end;
        } else {
            geometryError("Unsupported POLYLINE segment: " + tag);
        }
    }
    return result;
}

std::vector<Coordinate> linePoints(const ParsedLine& line) {
    std::vector<Coordinate> points;
    for (const Segment& segment : line.segments) {
        for (const Coordinate& coordinate : segment.coords) {
            if (points.empty() ||
                std::abs(points.back().x - coordinate.x) >= 1e-12 ||
                std::abs(points.back().y - coordinate.y) >= 1e-12) {
                points.push_back(coordinate);
            }
        }
    }
    return points;
}

bool hasArcSegments(const ParsedLine& line) {
    return std::any_of(line.segments.begin(), line.segments.end(),
                       [](const Segment& segment) { return segment.arc; });
}

void closeLine(std::vector<Coordinate>& points) {
    if (points.size() >= 2 &&
        (std::abs(points.front().x - points.back().x) >= 1e-12 ||
         std::abs(points.front().y - points.back().y) >= 1e-12)) {
        points.push_back(points.front());
    }
}

std::vector<std::uint8_t> writeLineString(
    const std::vector<Coordinate>& line, std::size_t dimension) {
    WkbWriter writer(dimension, zOffset(dimension, 2U));
    writer.appendUInt32(static_cast<std::uint32_t>(line.size()));
    writer.appendLineBody(line);
    return writer.take();
}

std::vector<std::uint8_t> writeCircularString(
    const std::vector<Segment>& arcs, std::size_t dimension) {
    // Chained arcs: [start, control, end, control2, end2, ...].
    std::vector<Coordinate> points;
    points.push_back(arcs.front().coords[0]);
    for (const Segment& arc : arcs) {
        points.push_back(arc.coords[1]);
        points.push_back(arc.coords[2]);
    }
    WkbWriter writer(dimension, zOffset(dimension, 8U));
    writer.appendUInt32(static_cast<std::uint32_t>(points.size()));
    writer.appendLineBody(points);
    return writer.take();
}

std::vector<std::uint8_t> writeCompoundCurve(const ParsedLine& line,
                                             std::size_t dimension) {
    // Maximal runs: straight runs -> LineString, arc runs -> CircularString.
    std::vector<std::vector<std::uint8_t>> children;
    std::size_t index = 0;
    while (index < line.segments.size()) {
        if (line.segments[index].arc) {
            std::vector<Segment> arcs;
            while (index < line.segments.size() &&
                   line.segments[index].arc) {
                arcs.push_back(line.segments[index]);
                ++index;
            }
            children.push_back(writeCircularString(arcs, dimension));
        } else {
            std::vector<Coordinate> run;
            run.insert(run.end(), line.segments[index].coords.begin(),
                       line.segments[index].coords.end());
            ++index;
            while (index < line.segments.size() &&
                   !line.segments[index].arc) {
                const std::vector<Coordinate>& next =
                    line.segments[index].coords;
                for (const Coordinate& coordinate : next) {
                    if (run.empty() ||
                        std::abs(run.back().x - coordinate.x) >= 1e-12 ||
                        std::abs(run.back().y - coordinate.y) >= 1e-12) {
                        run.push_back(coordinate);
                    }
                }
                ++index;
            }
            // Degenerate single-point runs are the shared start of a
            // following arc (the arc carries that point); WKB LineStrings
            // require at least two points.
            if (run.size() >= 2) {
                children.push_back(writeLineString(run, dimension));
            }
        }
    }
    if (children.size() == 1) {
        return children.front();
    }
    WkbWriter writer(dimension, zOffset(dimension, 9U));
    writer.appendUInt32(static_cast<std::uint32_t>(children.size()));
    for (const auto& child : children) {
        writer.appendRaw(child);
    }
    return writer.take();
}

std::vector<std::uint8_t> writePolyline(const IomObject& object,
                                        std::size_t dimension) {
    const ParsedLine line = parsePolylineSegments(object, dimension);
    if (!hasArcSegments(line)) {
        return writeLineString(linePoints(line), dimension);
    }
    return writeCompoundCurve(line, dimension);
}

std::vector<std::uint8_t> writeRing(const IomObject& boundary,
                                    std::size_t dimension) {
    // Ring = the concatenation of all boundary polylines.
    ParsedLine ring;
    const std::size_t count = countNamed(boundary, "polyline");
    for (std::size_t index = 0; index < count; ++index) {
        const auto polyline = objectNamed(boundary, "polyline", index);
        if (!polyline) {
            geometryError("Surface boundary member is not a POLYLINE");
        }
        ParsedLine part = parsePolylineSegments(*polyline, dimension);
        for (Segment& segment : part.segments) {
            ring.segments.push_back(std::move(segment));
        }
    }
    if (!hasArcSegments(ring)) {
        std::vector<Coordinate> points = linePoints(ring);
        closeLine(points);
        return writeLineString(points, dimension);
    }
    // Close curved rings by appending a straight segment when needed.
    if (!ring.segments.empty()) {
        const Coordinate& start = ring.segments.front().coords.front();
        const Coordinate& end = ring.segments.back().coords.back();
        if (std::abs(start.x - end.x) >= 1e-12 ||
            std::abs(start.y - end.y) >= 1e-12) {
            Segment closing;
            closing.coords.push_back(end);
            closing.coords.push_back(start);
            ring.segments.push_back(std::move(closing));
        }
    }
    return writeCompoundCurve(ring, dimension);
}

std::vector<std::uint8_t> writePolygon(const IomObject& object,
                                       std::size_t dimension) {
    requireTag(object, {"SURFACE", "AREA"});
    const auto boundary = objectNamed(object, "boundary");
    if (!boundary) {
        geometryError("Surface requires a boundary");
    }
    const std::vector<std::uint8_t> shell = writeRing(*boundary, dimension);
    const std::size_t holeCount = countNamed(object, "interior");
    std::vector<std::vector<std::uint8_t>> holes;
    for (std::size_t index = 0; index < holeCount; ++index) {
        const auto interior = objectNamed(object, "interior", index);
        if (!interior) {
            geometryError("Surface interior is not an object");
        }
        holes.push_back(writeRing(*interior, dimension));
    }

    const auto typeBase = [](const std::vector<std::uint8_t>& wkb) {
        const std::uint32_t code =
            static_cast<std::uint32_t>(wkb[1]) |
            (static_cast<std::uint32_t>(wkb[2]) << 8) |
            (static_cast<std::uint32_t>(wkb[3]) << 16) |
            (static_cast<std::uint32_t>(wkb[4]) << 24);
        return code >= 3000U ? code - 3000U
                              : code >= 1000U ? code - 1000U : code;
    };
    const bool hasArcs = typeBase(shell) >= 8U ||
                         std::any_of(holes.begin(), holes.end(),
                                     [&](const auto& hole) {
                                         return typeBase(hole) >= 8U;
                                     });

    WkbWriter writer(dimension, zOffset(dimension, hasArcs ? 10U : 3U));
    writer.appendUInt32(static_cast<std::uint32_t>(1U + holes.size()));
    writer.appendRaw(shell);
    for (const auto& hole : holes) {
        writer.appendRaw(hole);
    }
    return writer.take();
}

} // namespace

WkbGeometry IomToWkbConverter::toWkb(const iox::IomObject& geometry,
                                     std::size_t dimension) const {
    if (dimension != 2 && dimension != 3) {
        geometryError("Only 2D and 3D geometry is supported");
    }
    const std::string tag = geometry.tag().interlisName();
    WkbGeometry result;
    result.dimension = static_cast<int>(dimension);

    const auto typeBase = [](const std::vector<std::uint8_t>& wkb) {
        const std::uint32_t code =
            static_cast<std::uint32_t>(wkb[1]) |
            (static_cast<std::uint32_t>(wkb[2]) << 8) |
            (static_cast<std::uint32_t>(wkb[3]) << 16) |
            (static_cast<std::uint32_t>(wkb[4]) << 24);
        return code >= 3000U ? code - 3000U
                              : code >= 1000U ? code - 1000U : code;
    };

    if (tag == "COORD") {
        const Coordinate coordinate = parseCoordinate(geometry, dimension);
        WkbWriter writer(dimension, zOffset(dimension, 1U));
        writer.appendCoordinate(coordinate);
        result.bytes = writer.take();
        return result;
    }
    if (tag == "MULTICOORD") {
        const std::size_t count = countNamed(geometry, "coord");
        WkbWriter writer(dimension, zOffset(dimension, 4U));
        writer.appendUInt32(static_cast<std::uint32_t>(count));
        for (std::size_t index = 0; index < count; ++index) {
            const auto coordinate = objectNamed(geometry, "coord", index);
            if (!coordinate) {
                geometryError("MULTICOORD member is not an object");
            }
            const Coordinate point = parseCoordinate(*coordinate, dimension);
            WkbWriter child(dimension, zOffset(dimension, 1U));
            child.appendCoordinate(point);
            writer.appendRaw(child.take());
        }
        result.bytes = writer.take();
        return result;
    }
    if (tag == "POLYLINE") {
        result.bytes = writePolyline(geometry, dimension);
        result.hasCurves = typeBase(result.bytes) >= 8U;
        return result;
    }
    if (tag == "MULTIPOLYLINE") {
        const std::size_t count = countNamed(geometry, "polyline");
        std::vector<std::vector<std::uint8_t>> children;
        for (std::size_t index = 0; index < count; ++index) {
            const auto polyline = objectNamed(geometry, "polyline", index);
            if (!polyline) {
                geometryError("MULTIPOLYLINE member is not an object");
            }
            children.push_back(writePolyline(*polyline, dimension));
        }
        const bool hasCurves = std::any_of(
            children.begin(), children.end(), [&](const auto& child) {
                return typeBase(child) >= 8U;
            });
        WkbWriter writer(dimension, zOffset(dimension, hasCurves ? 11U : 5U));
        writer.appendUInt32(static_cast<std::uint32_t>(children.size()));
        for (const auto& child : children) {
            writer.appendRaw(child);
        }
        result.bytes = writer.take();
        result.hasCurves = hasCurves;
        return result;
    }
    if (tag == "SURFACE" || tag == "AREA") {
        result.bytes = writePolygon(geometry, dimension);
        result.hasCurves = typeBase(result.bytes) >= 8U;
        return result;
    }
    if (tag == "MULTISURFACE" || tag == "MULTIAREA") {
        const std::string memberName =
            tag == "MULTIAREA" ? "area" : "surface";
        const std::size_t count = countNamed(geometry, memberName);
        std::vector<std::vector<std::uint8_t>> children;
        for (std::size_t index = 0; index < count; ++index) {
            const auto surface = objectNamed(geometry, memberName, index);
            if (!surface) {
                geometryError("Multi-surface member is not an object");
            }
            children.push_back(writePolygon(*surface, dimension));
        }
        const bool hasCurves = std::any_of(
            children.begin(), children.end(), [&](const auto& child) {
                return typeBase(child) >= 8U;
            });
        WkbWriter writer(dimension, zOffset(dimension, hasCurves ? 12U : 6U));
        writer.appendUInt32(static_cast<std::uint32_t>(children.size()));
        for (const auto& child : children) {
            writer.appendRaw(child);
        }
        result.bytes = writer.take();
        result.hasCurves = hasCurves;
        return result;
    }
    geometryError("Unsupported IOM geometry tag: " + tag);
}

} // namespace geometry
} // namespace ili2db
