#include "ili2db/transfer/ObjectRowEncoder.h"

#include "RowEncoderSupport.h"
#include "ili2db/mapping/Column.h"
#include "ili2db/mapping/PropertyPath.h"
#include "ili2db/transfer/AssociationRowEncoder.h"
#include "ili2db/transfer/CollectionRowEncoder.h"
#include "ili2db/transfer/IdGenerator.h"
#include "ili2db/transfer/StructureRowEncoder.h"

#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace transfer {

namespace {

using mapping::ColumnMapping;
using mapping::ColumnSource;
using mapping::PropertyColumnSource;
using mapping::ScalarMapping;
using mapping::SystemColumnKind;
using mapping::SystemColumnSource;
using mapping::TableMapping;
using rowenc::bindReference;
using rowenc::findReferenceMapping;
using rowenc::findReferenceMappingByOrderColumn;
using rowenc::findScalarMapping;
using rowenc::propertyIomName;
using rowenc::propertyShortName;
using rowenc::transferError;
using rowenc::unsupported;

} // namespace

ObjectRowEncoder::ObjectRowEncoder(
    const mapping::MappingCatalog& catalog, const ValueCodec& codec,
    GeometryBridge& geometryBridge, GeometryValueBinder& geometryBinder,
    IdGenerator& idGenerator, const IdentityMap& identities,
    DeferredReferenceQueue& deferred)
    : catalog_(catalog),
      codec_(codec),
      geometryBridge_(geometryBridge),
      geometryBinder_(geometryBinder),
      idGenerator_(idGenerator),
      identities_(identities),
      deferred_(deferred) {}

std::vector<RowMutation> ObjectRowEncoder::encodeTopLevel(
    const iox::IomObject& object, const ObjectIdentity& identity,
    const ImportContext& context) const {
    const mapping::ClassMapping& classMapping =
        catalog_.classById(identity.concreteClass);

    std::vector<RowMutation> mutations;
    mutations.reserve(classMapping.inheritance.tableChain.size());
    for (const mapping::TableId& tableId :
         classMapping.inheritance.tableChain) {
        const TableMapping& table = catalog_.table(tableId);
        RowMutation mutation;
        mutation.table = tableId;

        for (const ColumnMapping& column : table.columns) {
            db::DbValue value = db::Null{};
            const ColumnSource& source = column.source;
            if (const auto* system =
                    std::get_if<SystemColumnSource>(&source)) {
                switch (system->kind) {
                case SystemColumnKind::InternalId:
                    value = db::DbValue{identity.sqlId};
                    break;
                case SystemColumnKind::BasketId:
                    value = db::DbValue{context.basketSqlId};
                    break;
                case SystemColumnKind::IliTid:
                    // T_Ili_Tid: the object's INTERLIS OID/TID
                    // (03 §8, 04 §7). UUIDOID columns store native uuid
                    // values, text OIDs the lexical string. When
                    // importTransferIds is off the identity carries no
                    // tid and the nullable column stays NULL.
                    if (identity.iliTid.has_value()) {
                        if (column.logicalKind ==
                            mapping::LogicalColumnKind::Uuid) {
                            value = db::DbValue{db::Uuid{
                                ValueCodec::normalizeUuid(
                                    *identity.iliTid)}};
                        } else {
                            value = db::DbValue{*identity.iliTid};
                        }
                    }
                    break;
                case SystemColumnKind::TypeDiscriminator:
                    if (!classMapping.inheritance.discriminatorValue
                             .has_value()) {
                        transferError(
                            "table has a t_type column but the class "
                            "carries no discriminator value",
                            object);
                    }
                    value = db::DbValue{
                        *classMapping.inheritance.discriminatorValue};
                    break;
                case SystemColumnKind::Sequence:
                case SystemColumnKind::ParentId:
                case SystemColumnKind::ParentAttribute:
                case SystemColumnKind::ParentType:
                case SystemColumnKind::DatasetName:
                    unsupported(object, "system column " +
                                            std::to_string(
                                                static_cast<int>(system->kind)),
                                "later phase-6 sub-steps");
                case SystemColumnKind::ReferenceOrder: {
                    // Ordered roles: the sequence column of an ordered
                    // reference stores the order_pos of the reference.
                    const mapping::ReferenceMapping* reference =
                        rowenc::findReferenceMappingByOrderColumn(
                            catalog_, tableId, column.id);
                    if (reference == nullptr) {
                        transferError("order column without reference "
                                      "mapping",
                                      object);
                    }
                    const std::string name = rowenc::propertyShortName(
                        reference->property.value);
                    if (object.valueCount(name) == 1) {
                        const auto referenceObject =
                            object.object(name, 0);
                        if (referenceObject.has_value() &&
                            referenceObject->isReference() &&
                            referenceObject->reference().orderPosition
                                .has_value()) {
                            value = db::DbValue{static_cast<std::int64_t>(
                                *referenceObject->reference()
                                     .orderPosition)};
                        }
                    }
                    break;
                }
                }
            } else if (const auto* propertySource =
                           std::get_if<PropertyColumnSource>(&source)) {
                const ScalarMapping* scalar = findScalarMapping(
                    catalog_, tableId, propertySource->path);
                if (scalar == nullptr) {
                    transferError("property column without scalar mapping",
                                  object);
                }
                const std::string name = propertyIomName(propertySource->path);
                if (object.valueCount(name) > 1) {
                    transferError("multi-valued value on scalar property '" +
                                      name + "'",
                                  object);
                }
                const auto lexical = object.primitive(name);
                if (lexical.has_value()) {
                    value = codec_.decodePrimitive(*lexical, *scalar);
                }
            } else if (const auto* referenceSource =
                           std::get_if<mapping::ReferenceColumnSource>(
                               &source)) {
                const mapping::ReferenceMapping* reference =
                    rowenc::findReferenceMapping(catalog_, tableId,
                                                 column.id);
                if (reference == nullptr) {
                    transferError("reference column without reference "
                                  "mapping",
                                  object);
                }
                // Attribute name candidates: the role name (standalone
                // references/associations), the owning association FQN
                // (embedded, XTF 2.3) or its local name (embedded, XTF
                // 2.4 namespaces).
                const std::string& fqn = reference->property.value;
                const std::string role = propertyShortName(fqn);
                const std::size_t dot = fqn.find_last_of('.');
                const std::string owner =
                    dot == std::string::npos ? std::string()
                                             : fqn.substr(0, dot);
                const std::string ownerLocal =
                    owner.substr(owner.find_last_of('.') + 1);
                std::string name;
                if (object.valueCount(role) > 0) {
                    name = role;
                } else if (!owner.empty() &&
                           object.valueCount(owner) > 0) {
                    name = owner;
                } else if (!ownerLocal.empty() &&
                           object.valueCount(ownerLocal) > 0) {
                    name = ownerLocal;
                } else {
                    name = role;
                }
                if (object.valueCount(name) > 1) {
                    transferError("multi-valued value on reference "
                                  "property '" + name + "'",
                                  object);
                }
                if (object.valueCount(name) == 1) {
                    const auto referenceObject = object.object(name, 0);
                    if (!referenceObject.has_value() ||
                        !referenceObject->isReference()) {
                        transferError("reference value is not a reference "
                                      "object",
                                      object);
                    }
                    value = rowenc::bindReference(
                        referenceObject->reference(), *reference, tableId,
                        column.id, identity.sqlId, context, identities_,
                        deferred_, object);
                }
            } else if (const auto* geometrySource =
                           std::get_if<mapping::GeometryColumnSource>(
                               &source)) {
                const mapping::GeometryMapping* geometry =
                    rowenc::findGeometryMapping(catalog_, tableId,
                                                column.id);
                if (geometry == nullptr) {
                    transferError("geometry column without geometry "
                                  "mapping",
                                  object);
                }
                const std::string name =
                    propertyShortName(geometry->property.value);
                if (object.valueCount(name) > 1) {
                    transferError("multi-valued value on geometry "
                                  "property '" + name + "'",
                                  object);
                }
                if (object.valueCount(name) == 1) {
                    const auto geometryObject = object.object(name, 0);
                    if (!geometryObject.has_value()) {
                        transferError("geometry value is not an object",
                                      object);
                    }
                    const GeometryValue converted =
                        geometryBridge_.toDatabaseGeometry(
                            *geometryObject, *geometry);
                    value = geometryBinder_.bind(converted);
                }
            }

            mutation.values.emplace_back(column.id, std::move(value));
        }
        mutations.push_back(std::move(mutation));
    }

    // Structures and collections of this object: parent links live in the
    // tables of the class's chain; nested instances recurse from there.
    const StructureRowEncoder structures(catalog_, codec_, idGenerator_,
                                         identities_, deferred_,
                                         geometryBridge_,
                                         geometryBinder_);
    const CollectionRowEncoder collections(catalog_, codec_, idGenerator_,
                                           identities_, deferred_);

    std::set<std::string> chainTables;
    for (const mapping::TableId& tableId :
         classMapping.inheritance.tableChain) {
        chainTables.insert(tableId.value);
    }
    std::set<std::string> chainClasses;
    for (const mapping::TableId& tableId :
         classMapping.inheritance.tableChain) {
        const TableMapping& table = catalog_.table(tableId);
        if (table.mappedClass.has_value()) {
            chainClasses.insert(table.mappedClass->value);
        }
    }

    for (const mapping::PropertyMapping& property :
         catalog_.relationalModel().properties()) {
        if (const auto* structure =
                std::get_if<mapping::StructureMapping>(&property)) {
            if (chainTables.count(structure->parent.parentTable.value) != 0) {
                structures.encode(object, *structure, identity.sqlId,
                                  context, mutations);
            }
        } else if (const auto* collection =
                       std::get_if<mapping::CollectionMapping>(&property)) {
            bool ownedByChainClass = false;
            for (const std::string& fqn : chainClasses) {
                if (collection->property.value.rfind(fqn + ".", 0) == 0) {
                    ownedByChainClass = true;
                    break;
                }
            }
            if (ownedByChainClass) {
                collections.encode(object, *collection, identity.sqlId,
                                   context, mutations);
            }
        }
    }

    // Secondary geometry tables (backends with one geometry column per
    // feature table): one 1:1 row per additional geometry property,
    // sharing the object's t_id.
    for (const mapping::PropertyMapping& property :
         catalog_.relationalModel().properties()) {
        const auto* geometry =
            std::get_if<mapping::GeometryMapping>(&property);
        if (geometry == nullptr) {
            continue;
        }
        const std::string owner =
            geometry->property.value.substr(
                0, geometry->property.value.find_last_of('.'));
        if (chainClasses.count(owner) == 0 ||
            chainTables.count(geometry->table.value) != 0) {
            continue;
        }
        const TableMapping& table = catalog_.table(geometry->table);
        if (table.kind != mapping::TableKind::SecondaryGeometry) {
            continue;
        }
        const std::string name = propertyShortName(geometry->property.value);
        if (object.valueCount(name) == 0) {
            continue;
        }
        RowMutation mutation;
        mutation.table = geometry->table;
        const auto geometryObject = object.object(name, 0);
        if (!geometryObject.has_value()) {
            transferError("geometry value is not an object", object);
        }
        const GeometryValue converted = geometryBridge_.toDatabaseGeometry(
            *geometryObject, *geometry);
        for (const ColumnMapping& column : table.columns) {
            db::DbValue value = db::Null{};
            if (const auto* system =
                    std::get_if<SystemColumnSource>(&column.source)) {
                switch (system->kind) {
                case SystemColumnKind::InternalId:
                    value = db::DbValue{identity.sqlId};
                    break;
                case SystemColumnKind::BasketId:
                    value = db::DbValue{context.basketSqlId};
                    break;
                default:
                    transferError("unexpected column in secondary "
                                  "geometry table",
                                  object);
                }
            } else if (column.id == geometry->column) {
                value = geometryBinder_.bind(converted);
            } else {
                transferError("unexpected column in secondary geometry "
                              "table",
                              object);
            }
            mutation.values.emplace_back(column.id, std::move(value));
        }
        mutations.push_back(std::move(mutation));
    }

    // Embedded associations: the container object carries association
    // payloads of association classes with their own tables (04 §14.2).
    const AssociationRowEncoder associations(catalog_, codec_,
                                             idGenerator_, identities_,
                                             deferred_);
    for (const mapping::ClassMapping& candidate :
         catalog_.relationalModel().classes()) {
        if (candidate.mainTable.value.empty()) {
            continue;  // embedded lightweight association, no table
        }
        const TableMapping& candidateTable =
            catalog_.table(candidate.mainTable);
        if (candidateTable.kind != mapping::TableKind::Association) {
            continue;
        }
        associations.encode(object, candidate, identity, context,
                            mutations);
    }

    // Fail closed on attributes the mapping does not cover: the model-
    // aware reader runs with lenient property handling (embedded
    // association attributes are not model properties for the pinned
    // baseline), so the encoder is the safety net against silently
    // dropped values.
    std::set<std::string> knownAttributes;
    const auto addKnown = [&](const model::PropertyId& property) {
        knownAttributes.insert(
            rowenc::propertyShortName(property.value));
    };
    for (const mapping::PropertyMapping& property :
         catalog_.relationalModel().properties()) {
        std::visit(
            [&](const auto& alternative) {
                using T = std::decay_t<decltype(alternative)>;
                if constexpr (std::is_same_v<T, mapping::ScalarMapping>) {
                    if (chainTables.count(alternative.table.value) != 0) {
                        addKnown(alternative.property);
                    }
                } else if constexpr (std::is_same_v<
                                         T,
                                         mapping::StructureMapping>) {
                    if (chainTables.count(
                            alternative.parent.parentTable.value) != 0) {
                        addKnown(alternative.property);
                    }
                } else if constexpr (std::is_same_v<
                                         T,
                                         mapping::CollectionMapping>) {
                    const std::string owner =
                        alternative.property.value.substr(
                            0, alternative.property.value.find_last_of('.'));
                    if (chainClasses.count(owner) != 0) {
                        addKnown(alternative.property);
                    }
                } else if constexpr (std::is_same_v<
                                         T,
                                         mapping::ReferenceMapping>) {
                    if (chainTables.count(alternative.sourceTable.value) !=
                        0) {
                        // Role name plus the embedded association names.
                        const std::string& fqn =
                            alternative.property.value;
                        const std::size_t dot = fqn.find_last_of('.');
                        if (dot != std::string::npos) {
                            const std::string owner = fqn.substr(0, dot);
                            if (chainClasses.count(owner) == 0) {
                                knownAttributes.insert(owner);
                                knownAttributes.insert(owner.substr(
                                    owner.find_last_of('.') + 1));
                            }
                        }
                        addKnown(alternative.property);
                    }
                } else if constexpr (std::is_same_v<
                                         T, mapping::GeometryMapping>) {
                    const std::string owner =
                        alternative.property.value.substr(
                            0, alternative.property.value.find_last_of('.'));
                    if (chainClasses.count(owner) != 0) {
                        addKnown(alternative.property);
                    }
                }
            },
            property);
    }
    for (const mapping::ClassMapping& candidate :
         catalog_.relationalModel().classes()) {
        if (candidate.mainTable.value.empty()) {
            continue;
        }
        const TableMapping& candidateTable =
            catalog_.table(candidate.mainTable);
        if (candidateTable.kind != mapping::TableKind::Association) {
            continue;
        }
        const std::string& fqn = candidate.classId.value;
        knownAttributes.insert(fqn);
        knownAttributes.insert(
            fqn.substr(fqn.find_last_of('.') + 1));
    }
    for (std::size_t attributeIndex = 0;
         attributeIndex < object.attributeCount(); ++attributeIndex) {
        const std::string& name =
            object.attributeName(attributeIndex).interlisName();
        if (knownAttributes.count(name) == 0) {
            transferError("unknown property '" + name + "' on class " +
                              classMapping.classId.value,
                          object);
        }
    }

    return mutations;
}

} // namespace transfer
} // namespace ili2db
