#include "ili2db/transfer/GeometryBridge.h"

#include "ili2db/core/Error.h"
#include "ili2db/geometry/Wkb.h"

#include "iox/IomObject.h"

#include <string>

namespace ili2db {
namespace transfer {

namespace {

[[noreturn]] void geometryError(const std::string& message) {
    throw Ili2dbError(ErrorCode::GeometryError, message);
}

} // namespace

GeometryValue GeometryBridge::toDatabaseGeometry(
    const iox::IomObject& geometry,
    const mapping::GeometryMapping& mapping) const {
    const ili2db::geometry::IomToWkbConverter converter;
    const ili2db::geometry::WkbGeometry wkb = converter.toWkb(
        geometry, static_cast<std::size_t>(mapping.dimension));
    GeometryValue value;
    value.wkb = std::move(wkb.bytes);
    value.srid = mapping.crs.code;
    value.dimension = mapping.dimension;
    return value;
}

iox::IomObject GeometryBridge::toIomGeometry(
    const db::GeometryDbValue& value,
    const mapping::GeometryMapping& mapping) const {
    (void)value;
    (void)mapping;
    geometryError("GeometryBridge::toIomGeometry is implemented with the "
                  "export pipeline in phase 7");
}

} // namespace transfer
} // namespace ili2db
