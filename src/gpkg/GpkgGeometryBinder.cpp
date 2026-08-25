#include "ili2db/gpkg/GpkgGeometryBinder.h"

#include "ili2db/gpkg/GeoPackageGeometryCodec.h"

#include <vector>

namespace ili2db {
namespace gpkg {

db::DbValue GpkgGeometryBinder::bind(
    const transfer::GeometryValue& geometry) const {
    const GeoPackageGeometryCodec codec;
    const std::vector<std::uint8_t> blob =
        codec.encode(geometry.wkb, geometry.srid, nullptr);
    return db::DbValue{db::GeometryDbValue{blob, geometry.srid}};
}

} // namespace gpkg
} // namespace ili2db
