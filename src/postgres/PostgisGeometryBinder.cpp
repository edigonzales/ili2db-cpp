#include "ili2db/postgres/PostgisGeometryBinder.h"

#include "ili2db/core/Error.h"

#include <string>

namespace ili2db {
namespace postgres {

db::DbValue PostgisGeometryBinder::bind(
    const transfer::GeometryValue& geometry) const {
    return db::DbValue{
        db::GeometryDbValue{geometry.wkb, geometry.srid}};
}

std::string PostgisGeometryBinder::insertExpression(
    std::size_t parameterIndex, int srid) const {
    return "ST_SetSRID(ST_GeomFromWKB($" + std::to_string(parameterIndex) +
           "), " + std::to_string(srid) + ")";
}

db::GeometryDbValue PostgisGeometryBinder::decode(
    const db::DbValue& value) const {
    (void)value;
    throw Ili2dbError(
        ErrorCode::UnsupportedFeature,
        "PostgisGeometryBinder::decode is implemented with the export "
        "pipeline in phase 7");
}

} // namespace postgres
} // namespace ili2db
