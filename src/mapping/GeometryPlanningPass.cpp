#include "PassHelpers.h"
#include "PlannerState.h"

#include "ili2db/model/ModelView.h"

#include <algorithm>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace mapping {

namespace {

using model::ClassInfo;
using model::GeometryInfo;
using model::GeometryKind;
using model::PropertyInfo;

/// Storage-side kind per INTERLIS geometry kind and line forms
/// (03-object-relational-mapping.md §13.1): arcs are preserved losslessly
/// via the SQL/MM curved types; pure straight line forms use the linear
/// types.
StorageGeometryKind storageKindOf(const GeometryInfo& geometry) {
    const bool curves = geometry.hasArcs;
    switch (geometry.kind) {
    case GeometryKind::Coord:
        return StorageGeometryKind::Point;
    case GeometryKind::MultiCoord:
        return StorageGeometryKind::MultiPoint;
    case GeometryKind::Polyline:
    case GeometryKind::DirectedPolyline:
        return curves ? StorageGeometryKind::CompoundCurve
                      : StorageGeometryKind::LineString;
    case GeometryKind::MultiPolyline:
        return curves ? StorageGeometryKind::MultiCurve
                      : StorageGeometryKind::MultiLineString;
    case GeometryKind::Surface:
    case GeometryKind::Area:
        return curves ? StorageGeometryKind::CurvePolygon
                      : StorageGeometryKind::Polygon;
    case GeometryKind::MultiSurface:
    case GeometryKind::MultiArea:
        return curves ? StorageGeometryKind::MultiSurface
                      : StorageGeometryKind::MultiPolygon;
    }
    return StorageGeometryKind::Point;
}

/// Resolves the CRS decision for a geometry property: the "epsg" meta
/// attribute convention (model layer) wins, then the default-crs option.
/// Fail closed when neither is available (03 §14: never silently 0/-1).
CrsBinding resolveCrs(const PlannerState& state,
                      const ClassInfo& owner,
                      const PropertyInfo& property) {
    if (const auto crs = state.view.crs(property.id)) {
        if (crs->code > 0 && !crs->authority.empty()) {
            CrsBinding binding;
            binding.authority = crs->authority;
            binding.code = crs->code;
            if (crs->coordinateDomain.has_value()) {
                binding.genericDomain = std::nullopt;
            }
            return binding;
        }
    }
    if (state.options.defaultCrs.has_value() &&
        state.options.defaultCrs->code > 0) {
        return *state.options.defaultCrs;
    }
    throwUnsupported(owner, &property,
                     "a geometry without a resolvable EPSG code",
                     "declare '!!@ epsg=<code>' on the coordinate domain "
                     "or model, or set --default-crs");
}

/// Adds the geometry column to the table (the per-table first geometry
/// column when the backend supports several; further geometries move to
/// secondary geometry tables, Java singleGeom rule).
void addGeometryColumn(PlannerState& state, TableMapping& table,
                       const ClassInfo& owner,
                       const PropertyInfo& property,
                       const GeometryInfo& geometry) {
    const StorageGeometryKind storage = storageKindOf(geometry);
    const CrsBinding crs = resolveCrs(state, owner, property);

    ColumnMapping column;
    column.sqlName = state.registry.allocateColumn(
        table.id, state.policy.preferredColumnName(
                      PropertyPath{{PropertyPathSegment{
                          PathSegmentKind::Property, property.id,
                          std::nullopt}}}),
        property.qualifiedName);
    column.id = ColumnId(columnIdValue(table.id.value, column.sqlName));
    column.logicalKind = LogicalColumnKind::Geometry;
    column.source = GeometryColumnSource{property.id};
    column.nullable = property.multiplicity.min == 0;
    column.geometry =
        GeometryColumnSpec{storage, geometry.dimension, crs};
    const ColumnId columnId = column.id;
    table.columns.push_back(std::move(column));

    GeometryMapping mapping;
    mapping.id = PropertyMappingId(
        propertyMappingIdValue(property.qualifiedName, table.id.value));
    mapping.property = property.id;
    mapping.table = table.id;
    mapping.column = columnId;
    mapping.interlisKind = geometry.kind;
    mapping.storageKind = storage;
    mapping.dimension = geometry.dimension;
    mapping.crs = crs;
    mapping.arcStorage = ArcStorage::PreserveCurves;
    state.propertyMappings.push_back(std::move(mapping));
}

/// Secondary geometry table (one geometry per feature table on backends
/// without multiple geometry columns): t_id is PK and FK to the main
/// table (1:1), plus the geometry column.
void addSecondaryGeometryTable(PlannerState& state, TableMapping& mainTable,
                               const ClassInfo& owner,
                               const PropertyInfo& property,
                               const GeometryInfo& geometry) {
    const StorageGeometryKind storage = storageKindOf(geometry);
    const CrsBinding crs = resolveCrs(state, owner, property);

    const std::string tableKey =
        mainTable.id.value + "." + property.name;
    TableMapping table;
    table.id = TableId(tableKey);
    table.kind = TableKind::SecondaryGeometry;
    table.mainTable = mainTable.id;
    table.sqlName = state.registry.allocateTable(
        {state.policy.preferredSecondaryTableName(
            owner, property, TableKind::SecondaryGeometry)},
        tableKey);

    addSystemColumns(state, table);
    // The row id doubles as the 1:1 link to the main table.
    if (state.options.createForeignKeys) {
        ForeignKeyMapping foreignKey;
        foreignKey.stableName =
            table.sqlName + "_" + std::string(kColumnInternalId);
        foreignKey.sourceTable = table.id;
        foreignKey.sourceColumns.push_back(
            ColumnId(columnIdValue(table.id.value,
                                   std::string(kColumnInternalId))));
        foreignKey.targetTable = mainTable.id;
        foreignKey.targetColumns.push_back(
            ColumnId(columnIdValue(mainTable.id.value,
                                   std::string(kColumnInternalId))));
        table.foreignKeys.push_back(std::move(foreignKey));
    }

    ColumnMapping column;
    column.sqlName = state.registry.allocateColumn(
        table.id, state.policy.preferredColumnName(
                      PropertyPath{{PropertyPathSegment{
                          PathSegmentKind::Property, property.id,
                          std::nullopt}}}),
        property.qualifiedName);
    column.id = ColumnId(columnIdValue(table.id.value, column.sqlName));
    column.logicalKind = LogicalColumnKind::Geometry;
    column.source = GeometryColumnSource{property.id};
    column.nullable = property.multiplicity.min == 0;
    column.geometry =
        GeometryColumnSpec{storage, geometry.dimension, crs};
    const ColumnId columnId = column.id;
    table.columns.push_back(std::move(column));

    const TableId tableId = table.id;
    state.tables.push_back(std::move(table));

    GeometryMapping mapping;
    mapping.id = PropertyMappingId(
        propertyMappingIdValue(property.qualifiedName, tableId.value));
    mapping.property = property.id;
    mapping.table = tableId;
    mapping.column = columnId;
    mapping.interlisKind = geometry.kind;
    mapping.storageKind = storage;
    mapping.dimension = geometry.dimension;
    mapping.crs = crs;
    mapping.arcStorage = ArcStorage::PreserveCurves;
    state.propertyMappings.push_back(std::move(mapping));
}

} // namespace

// ---------------------------------------------------------------------------
// GeometryPlanningPass: geometry properties become geometry columns; the
// per-table first geometry column is primary, further ones move to
// secondary geometry tables when the backend cannot hold several
// (02-architecture.md §10, Java singleGeom rule).
// ---------------------------------------------------------------------------
void planGeometryProperty(PlannerState& state, TableMapping& table,
                          const ClassInfo& owner,
                          const PropertyInfo& property,
                          std::vector<PropertyMappingId>& out) {
    const auto& geometry = std::get<GeometryInfo>(property.type.value);

    const bool tableHasGeometry = std::any_of(
        table.columns.begin(), table.columns.end(), [](const ColumnMapping& c) {
            return c.logicalKind == LogicalColumnKind::Geometry;
        });

    if (!tableHasGeometry ||
        state.capabilities.supportsMultipleGeometryColumns) {
        addGeometryColumn(state, table, owner, property, geometry);
        out.push_back(PropertyMappingId(propertyMappingIdValue(
            property.qualifiedName, table.id.value)));
        return;
    }
    addSecondaryGeometryTable(state, table, owner, property, geometry);
    out.push_back(PropertyMappingId(propertyMappingIdValue(
        property.qualifiedName, table.id.value + "." + property.name)));
}

} // namespace mapping
} // namespace ili2db
