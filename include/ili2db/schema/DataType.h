#pragma once

// Physical schema data types (08-class-and-api-specification.md §D.29,
// 05-database-backends.md §2.1). The schema IR must not know INTERLIS
// (02-architecture.md §7): geometry kinds are SQL/MM storage kinds, not
// INTERLIS geometry kinds.

#include <cstdint>
#include <string>
#include <variant>

namespace ili2db {
namespace schema {

// ---------------------------------------------------------------------------
// SQL/MM-oriented storage geometry kinds (05-database-backends.md §2.1).
// The curved kinds exist so that INTERLIS arcs can be stored losslessly
// (03-object-relational-mapping.md §13.2).
// ---------------------------------------------------------------------------
enum class GeometryKind {
    Point,
    MultiPoint,
    LineString,
    MultiLineString,
    Polygon,
    MultiPolygon,
    CircularString,
    CompoundCurve,
    CurvePolygon,
    MultiCurve,
    MultiSurface
};

/// Lowercase SQL/MM name, e.g. "point", "compoundcurve", "multisurface".
std::string geometryKindName(GeometryKind kind);

struct BooleanType final {};
struct Int32Type final {};
struct Int64Type final {};
struct DecimalType final {
    std::uint32_t precision = 9;
    std::uint32_t scale = 0;
};
struct DoubleType final {};
struct VarcharType final {
    std::uint32_t length = 255;
};
struct TextType final {};
struct UuidType final {};
struct DateType final {};
struct TimeType final {};
struct TimestampType final {
    bool withTimeZone = false;
};
struct BinaryType final {};
struct XmlType final {};
struct JsonType final {};
struct GeometryType final {
    GeometryKind kind = GeometryKind::Point;
    int dimension = 2;
    int srid = 0;
};

using DataType = std::variant<BooleanType,
                              Int32Type,
                              Int64Type,
                              DecimalType,
                              DoubleType,
                              VarcharType,
                              TextType,
                              UuidType,
                              DateType,
                              TimeType,
                              TimestampType,
                              BinaryType,
                              XmlType,
                              JsonType,
                              GeometryType>;

/// Stable type family name used by tests/introspection comparison, e.g.
/// "boolean", "integer", "numeric", "varchar", "geometry".
std::string dataTypeName(const DataType& type);

} // namespace schema
} // namespace ili2db
