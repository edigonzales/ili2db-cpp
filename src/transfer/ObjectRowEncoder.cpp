#include "ili2db/transfer/ObjectRowEncoder.h"

#include "RowEncoderSupport.h"
#include "ili2db/mapping/Column.h"
#include "ili2db/mapping/PropertyPath.h"
#include "ili2db/transfer/CollectionRowEncoder.h"
#include "ili2db/transfer/IdGenerator.h"
#include "ili2db/transfer/StructureRowEncoder.h"

#include <set>
#include <string>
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
using rowenc::findScalarMapping;
using rowenc::propertyIomName;
using rowenc::transferError;
using rowenc::unsupported;

} // namespace

ObjectRowEncoder::ObjectRowEncoder(
    const mapping::MappingCatalog& catalog, const ValueCodec& codec,
    GeometryBridge& geometryBridge, IdGenerator& idGenerator)
    : catalog_(catalog),
      codec_(codec),
      geometryBridge_(geometryBridge),
      idGenerator_(idGenerator) {}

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
                case SystemColumnKind::ReferenceOrder:
                case SystemColumnKind::DatasetName:
                    unsupported(object, "system column " +
                                            std::to_string(
                                                static_cast<int>(system->kind)),
                                "later phase-6 sub-steps");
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
            } else if (std::holds_alternative<
                           mapping::ReferenceColumnSource>(source)) {
                unsupported(object, "reference columns",
                            "phase-6 sub-step 6g");
            } else if (std::holds_alternative<
                           mapping::GeometryColumnSource>(source)) {
                unsupported(object, "geometry columns",
                            "phase-6 sub-step 6i");
            }

            mutation.values.emplace_back(column.id, std::move(value));
        }
        mutations.push_back(std::move(mutation));
    }

    // Structures and collections of this object: parent links live in the
    // tables of the class's chain; nested instances recurse from there.
    const StructureRowEncoder structures(catalog_, codec_, idGenerator_);
    const CollectionRowEncoder collections(catalog_, codec_, idGenerator_);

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
    return mutations;
}

} // namespace transfer
} // namespace ili2db
