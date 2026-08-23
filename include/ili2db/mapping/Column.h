#pragma once

// Logical columns of the mapping IR
// (08-class-and-api-specification.md §C.15–C.17).

#include "ili2db/mapping/MappingIds.h"
#include "ili2db/mapping/MappingOptions.h"
#include "ili2db/mapping/PropertyPath.h"

#include "ili2db/model/Ids.h"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>

namespace ili2db {
namespace mapping {

/// Backend-independent logical column type.
enum class LogicalColumnKind {
    Boolean,
    Int32,
    Int64,
    Decimal,
    Double,
    String,
    Uuid,
    Date,
    Time,
    Timestamp,
    Binary,
    Xml,
    Geometry
};

enum class SystemColumnKind {
    InternalId,        // T_Id
    IliTid,            // T_Ili_Tid
    TypeDiscriminator, // T_Type
    BasketId,          // T_basket
    DatasetName,       // T_datasetname
    Sequence,          // T_Seq
    ParentId,          // T_ParentId
    ParentAttribute,   // T_ParentAttr
    ParentType,        // T_ParentType
    ReferenceOrder
};

struct SystemColumnSource final {
    SystemColumnKind kind;
};

struct PropertyColumnSource final {
    PropertyPath path;
};

struct ReferenceColumnSource final {
    model::PropertyId property;
};

struct GeometryColumnSource final {
    model::PropertyId property;
};

using ColumnSource = std::variant<SystemColumnSource,
                                  PropertyColumnSource,
                                  ReferenceColumnSource,
                                  GeometryColumnSource>;

struct DecimalSpec final {
    std::uint32_t precision;
    std::uint32_t scale;
};

/// Storage-side geometry kinds (08-class-and-api-specification.md §C.12,
/// extended with the SQL/MM curved types required for lossless arc storage,
/// 03-object-relational-mapping.md §13.1).
enum class StorageGeometryKind {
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

struct GeometryColumnSpec final {
    StorageGeometryKind kind = StorageGeometryKind::Point;
    int dimension = 2;
    CrsBinding crs;
};

struct ColumnMapping final {
    ColumnId id;
    std::string sqlName;
    LogicalColumnKind logicalKind = LogicalColumnKind::String;
    ColumnSource source;
    bool nullable = true;
    bool primaryKey = false;
    std::optional<std::uint32_t> maxLength;
    std::optional<DecimalSpec> decimal;
    std::optional<GeometryColumnSpec> geometry;
};

} // namespace mapping
} // namespace ili2db
