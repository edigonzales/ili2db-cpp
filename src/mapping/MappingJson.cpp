// Canonical JSON serialization of the RelationalModel
// (07-test-and-compatibility-strategy.md §5, phase 2 contract).
//
// The canonical JSON contains no pointers, no addresses and no build paths;
// object order is the deterministic planner order; BackendCapabilities and
// the profile version are explicit.

#include "ili2db/core/JsonWriter.h"
#include "ili2db/mapping/RelationalModel.h"

#include <cstdint>
#include <string>

namespace ili2db {
namespace mapping {

namespace {

using ili2db::core::JsonArrayScope;
using ili2db::core::JsonObjectScope;
using ili2db::core::JsonWriter;

const char* tableKindName(TableKind kind) {
    switch (kind) {
    case TableKind::Association:
        return "association";
    case TableKind::Structure:
        return "structure";
    case TableKind::PrimitiveCollection:
        return "primitiveCollection";
    case TableKind::SecondaryGeometry:
        return "secondaryGeometry";
    case TableKind::Metadata:
        return "metadata";
    case TableKind::Object:
    default:
        return "object";
    }
}

const char* logicalKindName(LogicalColumnKind kind) {
    switch (kind) {
    case LogicalColumnKind::Boolean:
        return "boolean";
    case LogicalColumnKind::Int32:
        return "int32";
    case LogicalColumnKind::Int64:
        return "int64";
    case LogicalColumnKind::Decimal:
        return "decimal";
    case LogicalColumnKind::Double:
        return "double";
    case LogicalColumnKind::String:
        return "string";
    case LogicalColumnKind::Uuid:
        return "uuid";
    case LogicalColumnKind::Date:
        return "date";
    case LogicalColumnKind::Time:
        return "time";
    case LogicalColumnKind::Timestamp:
        return "timestamp";
    case LogicalColumnKind::Binary:
        return "binary";
    case LogicalColumnKind::Xml:
        return "xml";
    case LogicalColumnKind::Geometry:
        return "geometry";
    }
    return "string";
}

const char* systemColumnName(SystemColumnKind kind) {
    switch (kind) {
    case SystemColumnKind::InternalId:
        return "internalId";
    case SystemColumnKind::IliTid:
        return "iliTid";
    case SystemColumnKind::TypeDiscriminator:
        return "typeDiscriminator";
    case SystemColumnKind::BasketId:
        return "basketId";
    case SystemColumnKind::DatasetName:
        return "datasetName";
    case SystemColumnKind::Sequence:
        return "sequence";
    case SystemColumnKind::ParentId:
        return "parentId";
    case SystemColumnKind::ParentAttribute:
        return "parentAttribute";
    case SystemColumnKind::ParentType:
        return "parentType";
    case SystemColumnKind::ReferenceOrder:
        return "referenceOrder";
    }
    return "internalId";
}

const char* storageStrategyName(ClassStorageStrategy strategy) {
    switch (strategy) {
    case ClassStorageStrategy::Superclass:
        return "superclass";
    case ClassStorageStrategy::Subclass:
        return "subclass";
    case ClassStorageStrategy::NewClass:
        return "newClass";
    case ClassStorageStrategy::NewAndSubclass:
        return "newAndSubclass";
    }
    return "newClass";
}

const char* scalarKindName(model::ScalarKind kind) {
    switch (kind) {
    case model::ScalarKind::Boolean:
        return "boolean";
    case model::ScalarKind::Integer:
        return "integer";
    case model::ScalarKind::Decimal:
        return "decimal";
    case model::ScalarKind::Double:
        return "double";
    case model::ScalarKind::Text:
        return "text";
    case model::ScalarKind::Formatted:
        return "formatted";
    case model::ScalarKind::Enumeration:
        return "enumeration";
    case model::ScalarKind::Uuid:
        return "uuid";
    case model::ScalarKind::Xml:
        return "xml";
    case model::ScalarKind::Binary:
        return "binary";
    case model::ScalarKind::Unknown:
    default:
        return "unknown";
    }
}

const char* geometryKindName(model::GeometryKind kind) {
    switch (kind) {
    case model::GeometryKind::Coord:
        return "coord";
    case model::GeometryKind::MultiCoord:
        return "multiCoord";
    case model::GeometryKind::Polyline:
        return "polyline";
    case model::GeometryKind::DirectedPolyline:
        return "directedPolyline";
    case model::GeometryKind::MultiPolyline:
        return "multiPolyline";
    case model::GeometryKind::Surface:
        return "surface";
    case model::GeometryKind::Area:
        return "area";
    case model::GeometryKind::MultiSurface:
        return "multiSurface";
    case model::GeometryKind::MultiArea:
        return "multiArea";
    }
    return "coord";
}

const char* storageGeometryKindName(StorageGeometryKind kind) {
    switch (kind) {
    case StorageGeometryKind::Point:
        return "point";
    case StorageGeometryKind::MultiPoint:
        return "multiPoint";
    case StorageGeometryKind::LineString:
        return "lineString";
    case StorageGeometryKind::MultiLineString:
        return "multiLineString";
    case StorageGeometryKind::Polygon:
        return "polygon";
    case StorageGeometryKind::MultiPolygon:
        return "multiPolygon";
    case StorageGeometryKind::CircularString:
        return "circularString";
    case StorageGeometryKind::CompoundCurve:
        return "compoundCurve";
    case StorageGeometryKind::CurvePolygon:
        return "curvePolygon";
    case StorageGeometryKind::MultiCurve:
        return "multiCurve";
    case StorageGeometryKind::MultiSurface:
        return "multiSurface";
    }
    return "point";
}

const char* strongnessName(model::RoleStrongness strongness) {
    switch (strongness) {
    case model::RoleStrongness::Aggregation:
        return "aggregation";
    case model::RoleStrongness::Composition:
        return "composition";
    case model::RoleStrongness::Association:
    default:
        return "association";
    }
}

void writeColumnSource(JsonWriter& writer, const ColumnSource& source) {
    JsonObjectScope object(writer);
    object.next();
    if (const auto* system = std::get_if<SystemColumnSource>(&source)) {
        writer.raw("\"system\": ");
        writer.string(systemColumnName(system->kind));
    } else if (const auto* property =
                   std::get_if<PropertyColumnSource>(&source)) {
        writer.raw("\"property\": ");
        JsonObjectScope propertyObject(writer);
        propertyObject.next();
        writer.raw("\"path\": ");
        writer.string(property->path.canonicalKey());
    } else if (const auto* reference =
                   std::get_if<ReferenceColumnSource>(&source)) {
        writer.raw("\"reference\": ");
        JsonObjectScope referenceObject(writer);
        referenceObject.next();
        writer.raw("\"property\": ");
        writer.string(reference->property.value);
    } else {
        const auto* geometry = std::get_if<GeometryColumnSource>(&source);
        writer.raw("\"geometry\": ");
        JsonObjectScope geometryObject(writer);
        geometryObject.next();
        writer.raw("\"property\": ");
        writer.string(geometry != nullptr ? geometry->property.value
                                          : std::string());
    }
}

void writeColumn(JsonWriter& writer, const ColumnMapping& column) {
    JsonObjectScope object(writer);
    object.next();
    writer.raw("\"id\": ");
    writer.string(column.id.value);
    object.next();
    writer.raw("\"sqlName\": ");
    writer.string(column.sqlName);
    object.next();
    writer.raw("\"logicalKind\": ");
    writer.string(logicalKindName(column.logicalKind));
    object.next();
    writer.raw("\"source\": ");
    writeColumnSource(writer, column.source);
    object.next();
    writer.raw("\"nullable\": ");
    writer.boolean(column.nullable);
    object.next();
    writer.raw("\"primaryKey\": ");
    writer.boolean(column.primaryKey);
    object.next();
    writer.raw("\"maxLength\": ");
    if (column.maxLength.has_value()) {
        writer.number(static_cast<std::uint64_t>(*column.maxLength));
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"decimal\": ");
    if (column.decimal.has_value()) {
        JsonObjectScope decimal(writer);
        decimal.next();
        writer.raw("\"precision\": ");
        writer.number(static_cast<std::uint64_t>(column.decimal->precision));
        decimal.next();
        writer.raw("\"scale\": ");
        writer.number(static_cast<std::uint64_t>(column.decimal->scale));
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"geometry\": ");
    if (column.geometry.has_value()) {
        JsonObjectScope geometry(writer);
        geometry.next();
        writer.raw("\"storageKind\": ");
        writer.string(storageGeometryKindName(column.geometry->kind));
        geometry.next();
        writer.raw("\"dimension\": ");
        writer.number(static_cast<std::uint64_t>(column.geometry->dimension));
        geometry.next();
        writer.raw("\"crs\": ");
        JsonObjectScope crs(writer);
        crs.next();
        writer.raw("\"authority\": ");
        writer.string(column.geometry->crs.authority);
        crs.next();
        writer.raw("\"code\": ");
        writer.numberSigned(column.geometry->crs.code);
        crs.next();
        writer.raw("\"genericDomain\": ");
        if (column.geometry->crs.genericDomain.has_value()) {
            writer.string(column.geometry->crs.genericDomain->value);
        } else {
            writer.null();
        }
    } else {
        writer.null();
    }
}

void writeTable(JsonWriter& writer, const TableMapping& table) {
    JsonObjectScope object(writer);
    object.next();
    writer.raw("\"id\": ");
    writer.string(table.id.value);
    object.next();
    writer.raw("\"sqlName\": ");
    writer.string(table.sqlName);
    object.next();
    writer.raw("\"kind\": ");
    writer.string(tableKindName(table.kind));
    object.next();
    writer.raw("\"mappedClass\": ");
    if (table.mappedClass.has_value()) {
        writer.string(table.mappedClass->value);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"mainTable\": ");
    if (table.mainTable.has_value()) {
        writer.string(table.mainTable->value);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"columns\": ");
    {
        JsonArrayScope array(writer);
        for (const ColumnMapping& column : table.columns) {
            array.next();
            writeColumn(writer, column);
        }
    }
    object.next();
    writer.raw("\"foreignKeys\": ");
    {
        JsonArrayScope array(writer);
        for (const ForeignKeyMapping& foreignKey : table.foreignKeys) {
            array.next();
            JsonObjectScope fk(writer);
            fk.next();
            writer.raw("\"stableName\": ");
            writer.string(foreignKey.stableName);
            fk.next();
            writer.raw("\"targetTable\": ");
            writer.string(foreignKey.targetTable.value);
            fk.next();
            writer.raw("\"sourceColumns\": ");
            {
                JsonArrayScope sourceColumns(writer);
                for (const ColumnId& column : foreignKey.sourceColumns) {
                    sourceColumns.next();
                    writer.string(column.value);
                }
            }
            fk.next();
            writer.raw("\"targetColumns\": ");
            {
                JsonArrayScope targetColumns(writer);
                for (const ColumnId& column : foreignKey.targetColumns) {
                    targetColumns.next();
                    writer.string(column.value);
                }
            }
        }
    }
    object.next();
    writer.raw("\"indexes\": ");
    {
        JsonArrayScope array(writer);
        for (const IndexMapping& index : table.indexes) {
            array.next();
            JsonObjectScope indexObject(writer);
            indexObject.next();
            writer.raw("\"stableName\": ");
            writer.string(index.stableName);
            indexObject.next();
            writer.raw("\"columns\": ");
            {
                JsonArrayScope columns(writer);
                for (const ColumnId& column : index.columns) {
                    columns.next();
                    writer.string(column.value);
                }
            }
            indexObject.next();
            writer.raw("\"unique\": ");
            writer.boolean(index.unique);
            indexObject.next();
            writer.raw("\"spatial\": ");
            writer.boolean(index.spatial);
        }
    }
}

void writeClass(JsonWriter& writer, const ClassMapping& klass) {
    JsonObjectScope object(writer);
    object.next();
    writer.raw("\"classId\": ");
    writer.string(klass.classId.value);
    object.next();
    writer.raw("\"mainTable\": ");
    writer.string(klass.mainTable.value);
    object.next();
    writer.raw("\"inheritance\": ");
    {
        JsonObjectScope inheritance(writer);
        inheritance.next();
        writer.raw("\"classId\": ");
        writer.string(klass.inheritance.classId.value);
        inheritance.next();
        writer.raw("\"strategy\": ");
        writer.string(storageStrategyName(klass.inheritance.strategy));
        inheritance.next();
        writer.raw("\"baseClass\": ");
        if (klass.inheritance.baseClass.has_value()) {
            writer.string(klass.inheritance.baseClass->value);
        } else {
            writer.null();
        }
        inheritance.next();
        writer.raw("\"tableChain\": ");
        {
            JsonArrayScope chain(writer);
            for (const TableId& table : klass.inheritance.tableChain) {
                chain.next();
                writer.string(table.value);
            }
        }
        inheritance.next();
        writer.raw("\"discriminatorValue\": ");
        if (klass.inheritance.discriminatorValue.has_value()) {
            writer.string(*klass.inheritance.discriminatorValue);
        } else {
            writer.null();
        }
    }
    object.next();
    writer.raw("\"oid\": ");
    if (klass.oid.has_value()) {
        JsonObjectScope oid(writer);
        oid.next();
        writer.raw("\"column\": ");
        writer.string(klass.oid->column.value);
        oid.next();
        writer.raw("\"domain\": ");
        if (klass.oid->domain.has_value()) {
            writer.string(klass.oid->domain->value);
        } else {
            writer.null();
        }
        oid.next();
        writer.raw("\"uuid\": ");
        writer.boolean(klass.oid->uuid);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"properties\": ");
    {
        JsonArrayScope properties(writer);
        for (const PropertyMappingId& property : klass.properties) {
            properties.next();
            writer.string(property.value);
        }
    }
    object.next();
    writer.raw("\"topLevelTransferable\": ");
    writer.boolean(klass.topLevelTransferable);
    object.next();
    writer.raw("\"embeddedRole\": ");
    if (klass.embeddedRole.has_value()) {
        writer.string(klass.embeddedRole->value);
    } else {
        writer.null();
    }
}

void writeProperty(JsonWriter& writer, const PropertyMapping& property) {
    if (const auto* scalar = std::get_if<ScalarMapping>(&property)) {
        JsonObjectScope object(writer);
        object.next();
        writer.raw("\"kind\": \"scalar\"");
        object.next();
        writer.raw("\"id\": ");
        writer.string(scalar->id.value);
        object.next();
        writer.raw("\"property\": ");
        writer.string(scalar->property.value);
        object.next();
        writer.raw("\"path\": ");
        writer.string(scalar->path.canonicalKey());
        object.next();
        writer.raw("\"table\": ");
        writer.string(scalar->table.value);
        object.next();
        writer.raw("\"column\": ");
        writer.string(scalar->column.value);
        object.next();
        writer.raw("\"scalarKind\": ");
        writer.string(scalarKindName(scalar->scalarKind));
        return;
    }
    if (const auto* collection =
            std::get_if<CollectionMapping>(&property)) {
        JsonObjectScope object(writer);
        object.next();
        writer.raw("\"kind\": \"collection\"");
        object.next();
        writer.raw("\"id\": ");
        writer.string(collection->id.value);
        object.next();
        writer.raw("\"property\": ");
        writer.string(collection->property.value);
        object.next();
        writer.raw("\"table\": ");
        writer.string(collection->table.value);
        object.next();
        writer.raw("\"rowIdColumn\": ");
        writer.string(collection->rowIdColumn.value);
        object.next();
        writer.raw("\"parentIdColumn\": ");
        writer.string(collection->parentIdColumn.value);
        object.next();
        writer.raw("\"valueColumn\": ");
        writer.string(collection->valueColumn.value);
        object.next();
        writer.raw("\"sequenceColumn\": ");
        if (collection->sequenceColumn.has_value()) {
            writer.string(collection->sequenceColumn->value);
        } else {
            writer.null();
        }
        object.next();
        writer.raw("\"ordered\": ");
        writer.boolean(collection->ordered);
        object.next();
        writer.raw("\"referenceValues\": ");
        writer.boolean(collection->referenceValues);
        object.next();
        writer.raw("\"externalReferenceValues\": ");
        writer.boolean(collection->externalReferenceValues);
        return;
    }
    if (const auto* structure =
            std::get_if<StructureMapping>(&property)) {
        JsonObjectScope object(writer);
        object.next();
        writer.raw("\"kind\": \"structure\"");
        object.next();
        writer.raw("\"id\": ");
        writer.string(structure->id.value);
        object.next();
        writer.raw("\"property\": ");
        writer.string(structure->property.value);
        object.next();
        writer.raw("\"structureClass\": ");
        writer.string(structure->structureClass.value);
        object.next();
        writer.raw("\"table\": ");
        writer.string(structure->table.value);
        object.next();
        writer.raw("\"parentTable\": ");
        writer.string(structure->parent.parentTable.value);
        object.next();
        writer.raw("\"ownerProperty\": ");
        writer.string(structure->parent.ownerProperty.value);
        object.next();
        writer.raw("\"parentIdColumn\": ");
        writer.string(structure->parent.parentIdColumn.value);
        object.next();
        writer.raw("\"parentAttributeColumn\": ");
        if (structure->parent.parentAttributeColumn.has_value()) {
            writer.string(structure->parent.parentAttributeColumn->value);
        } else {
            writer.null();
        }
        object.next();
        writer.raw("\"parentTypeColumn\": ");
        if (structure->parent.parentTypeColumn.has_value()) {
            writer.string(structure->parent.parentTypeColumn->value);
        } else {
            writer.null();
        }
        object.next();
        writer.raw("\"sequenceColumn\": ");
        if (structure->parent.sequenceColumn.has_value()) {
            writer.string(structure->parent.sequenceColumn->value);
        } else {
            writer.null();
        }
        object.next();
        writer.raw("\"ordered\": ");
        writer.boolean(structure->ordered);
        return;
    }
    if (const auto* reference =
            std::get_if<ReferenceMapping>(&property)) {
        JsonObjectScope object(writer);
        object.next();
        writer.raw("\"kind\": \"reference\"");
        object.next();
        writer.raw("\"id\": ");
        writer.string(reference->id.value);
        object.next();
        writer.raw("\"property\": ");
        writer.string(reference->property.value);
        object.next();
        writer.raw("\"sourceTable\": ");
        writer.string(reference->sourceTable.value);
        object.next();
        writer.raw("\"valueColumn\": ");
        writer.string(reference->valueColumn.value);
        object.next();
        writer.raw("\"storage\": ");
        writer.string(reference->storage == ReferenceStorage::InternalSqlId
                          ? "internalSqlId"
                          : "externalIliTid");
        object.next();
        writer.raw("\"targets\": ");
        {
            JsonArrayScope targets(writer);
            for (const ReferenceTarget& target : reference->targets) {
                targets.next();
                JsonObjectScope targetObject(writer);
                targetObject.next();
                writer.raw("\"classId\": ");
                writer.string(target.classId.value);
                targetObject.next();
                writer.raw("\"table\": ");
                writer.string(target.table.value);
            }
        }
        object.next();
        writer.raw("\"external\": ");
        writer.boolean(reference->external);
        object.next();
        writer.raw("\"strongness\": ");
        writer.string(strongnessName(reference->strongness));
        object.next();
        writer.raw("\"orderColumn\": ");
        if (reference->orderColumn.has_value()) {
            writer.string(reference->orderColumn->value);
        } else {
            writer.null();
        }
        return;
    }
    const auto& geometry = std::get<GeometryMapping>(property);
    JsonObjectScope object(writer);
    object.next();
    writer.raw("\"kind\": \"geometry\"");
    object.next();
    writer.raw("\"id\": ");
    writer.string(geometry.id.value);
    object.next();
    writer.raw("\"property\": ");
    writer.string(geometry.property.value);
    object.next();
    writer.raw("\"table\": ");
    writer.string(geometry.table.value);
    object.next();
    writer.raw("\"column\": ");
    writer.string(geometry.column.value);
    object.next();
    writer.raw("\"interlisKind\": ");
    writer.string(geometryKindName(geometry.interlisKind));
    object.next();
    writer.raw("\"storageKind\": ");
    writer.string(storageGeometryKindName(geometry.storageKind));
    object.next();
    writer.raw("\"dimension\": ");
    writer.numberSigned(geometry.dimension);
    object.next();
    writer.raw("\"crs\": ");
    {
        JsonObjectScope crs(writer);
        crs.next();
        writer.raw("\"authority\": ");
        writer.string(geometry.crs.authority);
        crs.next();
        writer.raw("\"code\": ");
        writer.numberSigned(geometry.crs.code);
        crs.next();
        writer.raw("\"genericDomain\": ");
        if (geometry.crs.genericDomain.has_value()) {
            writer.string(geometry.crs.genericDomain->value);
        } else {
            writer.null();
        }
    }
    object.next();
    writer.raw("\"arcStorage\": ");
    writer.string(geometry.arcStorage == ArcStorage::PreserveCurves
                      ? "preserveCurves"
                      : "stroke");
    object.next();
    writer.raw("\"arcTolerance\": ");
    if (geometry.arcTolerance.has_value()) {
        writer.number(*geometry.arcTolerance);
    } else {
        writer.null();
    }
}

void writeCapabilities(JsonWriter& writer,
                       const BackendCapabilities& capabilities) {
    JsonObjectScope object(writer);
    object.next();
    writer.raw("\"backendId\": ");
    writer.string(capabilities.backendId);
    object.next();
    writer.raw("\"maxIdentifierLength\": ");
    writer.number(static_cast<std::uint64_t>(
        capabilities.maxIdentifierLength));
    object.next();
    writer.raw("\"supportsMultipleGeometryColumns\": ");
    writer.boolean(capabilities.supportsMultipleGeometryColumns);
    object.next();
    writer.raw("\"supportsNativeUuid\": ");
    writer.boolean(capabilities.supportsNativeUuid);
    object.next();
    writer.raw("\"supportsArrays\": ");
    writer.boolean(capabilities.supportsArrays);
    object.next();
    writer.raw("\"supportsJson\": ");
    writer.boolean(capabilities.supportsJson);
    object.next();
    writer.raw("\"supportsCurvedGeometry\": ");
    writer.boolean(capabilities.supportsCurvedGeometry);
    object.next();
    writer.raw("\"curvedGeometryRequiresExtensionRegistration\": ");
    writer.boolean(capabilities.curvedGeometryRequiresExtensionRegistration);
}

} // namespace

std::string toCanonicalJson(const RelationalModel& model) {
    JsonWriter writer;
    {
        JsonObjectScope root(writer);
        root.next();
        writer.raw("\"format\": \"ili2db-inspect-mapping\"");
        root.next();
        writer.raw("\"formatVersion\": 1");
        root.next();
        writer.raw("\"profile\": ");
        writer.string(model.profile());
        root.next();
        writer.raw("\"backend\": ");
        writeCapabilities(writer, model.capabilities());
        root.next();
        writer.raw("\"tables\": ");
        {
            JsonArrayScope tables(writer);
            for (const TableMapping& table : model.tables()) {
                tables.next();
                writeTable(writer, table);
            }
        }
        root.next();
        writer.raw("\"classes\": ");
        {
            JsonArrayScope classes(writer);
            for (const ClassMapping& klass : model.classes()) {
                classes.next();
                writeClass(writer, klass);
            }
        }
        root.next();
        writer.raw("\"properties\": ");
        {
            JsonArrayScope properties(writer);
            for (const PropertyMapping& property : model.properties()) {
                properties.next();
                writeProperty(writer, property);
            }
        }
        root.next();
        writer.raw("\"metadataPlan\": ");
        {
            JsonObjectScope metadata(writer);
            metadata.next();
            writer.raw("\"profile\": ");
            writer.string(model.metadataPlan().profile);
            metadata.next();
            writer.raw("\"settings\": ");
            {
                JsonArrayScope settings(writer);
                for (const auto& setting :
                     model.metadataPlan().settings) {
                    settings.next();
                    JsonArrayScope pair(writer);
                    pair.next();
                    writer.string(setting.first);
                    pair.next();
                    writer.string(setting.second);
                }
            }
            metadata.next();
            writer.raw("\"classNames\": ");
            {
                JsonArrayScope entries(writer);
                for (const auto& entry :
                     model.metadataPlan().classNames) {
                    entries.next();
                    JsonObjectScope object(writer);
                    object.next();
                    writer.raw("\"iliName\": ");
                    writer.string(entry.iliName);
                    object.next();
                    writer.raw("\"sqlName\": ");
                    writer.string(entry.sqlName);
                }
            }
            metadata.next();
            writer.raw("\"attributeNames\": ");
            {
                JsonArrayScope entries(writer);
                for (const auto& entry :
                     model.metadataPlan().attributeNames) {
                    entries.next();
                    JsonObjectScope object(writer);
                    object.next();
                    writer.raw("\"iliName\": ");
                    writer.string(entry.iliName);
                    object.next();
                    writer.raw("\"ownerSqlTable\": ");
                    writer.string(entry.ownerSqlTable);
                    object.next();
                    writer.raw("\"sqlName\": ");
                    writer.string(entry.sqlName);
                }
            }
            metadata.next();
            writer.raw("\"inheritance\": ");
            {
                JsonArrayScope entries(writer);
                for (const auto& entry :
                     model.metadataPlan().inheritance) {
                    entries.next();
                    JsonObjectScope object(writer);
                    object.next();
                    writer.raw("\"classIliName\": ");
                    writer.string(entry.classIliName);
                    object.next();
                    writer.raw("\"strategy\": ");
                    writer.string(entry.strategy);
                    object.next();
                    writer.raw("\"baseClass\": ");
                    if (entry.baseClass.has_value()) {
                        writer.string(*entry.baseClass);
                    } else {
                        writer.null();
                    }
                    object.next();
                    writer.raw("\"tableChain\": ");
                    {
                        JsonArrayScope chain(writer);
                        for (const std::string& table :
                             entry.tableChain) {
                            chain.next();
                            writer.string(table);
                        }
                    }
                    object.next();
                    writer.raw("\"discriminatorValue\": ");
                    if (entry.discriminatorValue.has_value()) {
                        writer.string(*entry.discriminatorValue);
                    } else {
                        writer.null();
                    }
                }
            }
        }
    }
    writer.raw("\n");
    return writer.take();
}

} // namespace mapping
} // namespace ili2db
