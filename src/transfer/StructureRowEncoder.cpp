#include "ili2db/transfer/StructureRowEncoder.h"

#include "RowEncoderSupport.h"
#include "ili2db/transfer/CollectionRowEncoder.h"
#include "ili2db/transfer/IdGenerator.h"

#include "ili2db/mapping/Column.h"

#include "iox/IomName.h"

#include <optional>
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
using mapping::SystemColumnKind;
using mapping::SystemColumnSource;
using mapping::TableMapping;
using rowenc::findScalarMapping;
using rowenc::propertyIomName;
using rowenc::propertyShortName;
using rowenc::transferError;
using rowenc::unsupported;

/// The pinned iox-cpp reader represents structure attributes in two IOM
/// shapes (observed baseline contract):
///  - ordered (LIST/BAG of structure): one object per instance, tagged
///    with the structure class; members are its attributes.
///  - single (0..1): one object per MEMBER, tagged with the member name;
///    simple members carry a primitive "text" attribute, nested members
///    their own flattened member attributes.
/// This helper normalizes the 0..1 member list into an instance-shaped
/// object so the row encoder reads members uniformly.
iox::IomObject buildInstance(const iox::IomObject& owner,
                             std::string_view attribute,
                             std::string_view structureClassFqn) {
    const iox::IomName instanceTag{std::string(structureClassFqn)};
    iox::IomObject instance(instanceTag);
    instance.setSourceLocation(owner.sourceLocation());
    const std::size_t count = owner.valueCount(attribute);
    for (std::size_t index = 0; index < count; ++index) {
        const auto member = owner.object(attribute, index);
        if (!member.has_value()) {
            transferError("structure member is not an object", owner);
        }
        const std::string memberName = member->tag().interlisName();
        if (member->isReference()) {
            instance.appendObject(iox::IomName(memberName), *member);
            continue;
        }
        const auto text = member->primitive("text");
        if (text.has_value()) {
            instance.setPrimitive(iox::IomName(memberName),
                                  std::string(*text));
            continue;
        }
        // Nested structure member: its attributes are the flattened
        // sub-members; re-wrap them as objects under the member name.
        for (std::size_t attributeIndex = 0;
             attributeIndex < member->attributeCount(); ++attributeIndex) {
            const iox::IomName& subName =
                member->attributeName(attributeIndex);
            for (std::size_t valueIndex = 0;
                 valueIndex < member->valueCount(subName.interlisName());
                 ++valueIndex) {
                const iox::IomValue& value =
                    member->value(subName.interlisName(), valueIndex);
                if (value.isObject()) {
                    instance.appendObject(iox::IomName(memberName),
                                          value.object());
                } else {
                    iox::IomObject leaf(subName);
                    leaf.appendPrimitive(iox::IomName("text"),
                                         value.primitive());
                    instance.appendObject(iox::IomName(memberName),
                                          std::move(leaf));
                }
            }
        }
    }
    return instance;
}

} // namespace

StructureRowEncoder::StructureRowEncoder(
    const mapping::MappingCatalog& catalog, const ValueCodec& codec,
    IdGenerator& idGenerator, const IdentityMap& identities,
    DeferredReferenceQueue& deferred)
    : catalog_(catalog),
      codec_(codec),
      idGenerator_(idGenerator),
      identities_(identities),
      deferred_(deferred) {}

void StructureRowEncoder::encode(
    const iox::IomObject& owner, const mapping::StructureMapping& mapping,
    std::int64_t parentSqlId, const ImportContext& context,
    std::vector<RowMutation>& out) const {
    const std::string name = propertyShortName(mapping.property.value);
    const std::size_t count = owner.valueCount(name);
    if (mapping.ordered) {
        for (std::size_t index = 0; index < count; ++index) {
            const auto child = owner.object(name, index);
            if (!child.has_value()) {
                transferError("structure value is not an object", owner);
            }
            encodeRow(*child, mapping, parentSqlId,
                      std::optional<std::int64_t>(
                          static_cast<std::int64_t>(index)),
                      context, out);
        }
        return;
    }
    if (count == 0) {
        return;
    }
    // Single structure: reassemble the one instance from the member list.
    const iox::IomObject instance =
        buildInstance(owner, name, mapping.structureClass.value);
    encodeRow(instance, mapping, parentSqlId, std::nullopt, context, out);
}

void StructureRowEncoder::encodeRow(
    const iox::IomObject& structure,
    const mapping::StructureMapping& mapping, std::int64_t parentSqlId,
    std::optional<std::int64_t> sequence, const ImportContext& context,
    std::vector<RowMutation>& out) const {
    const TableMapping& table = catalog_.table(mapping.table);
    const std::int64_t rowId = idGenerator_.nextId();

    RowMutation mutation;
    mutation.table = mapping.table;
    for (const ColumnMapping& column : table.columns) {
        db::DbValue value = db::Null{};
        const ColumnSource& source = column.source;
        if (const auto* system = std::get_if<SystemColumnSource>(&source)) {
            switch (system->kind) {
            case SystemColumnKind::InternalId:
                value = db::DbValue{rowId};
                break;
            case SystemColumnKind::BasketId:
                value = db::DbValue{context.basketSqlId};
                break;
            case SystemColumnKind::Sequence:
                if (sequence.has_value()) {
                    value = db::DbValue{*sequence};
                }
                break;
            case SystemColumnKind::ParentId:
                // Only the parent link of THIS (owner, attribute) pair;
                // shared structure tables may carry further parent
                // columns of other owners, which stay NULL.
                if (column.id == mapping.parent.parentIdColumn) {
                    value = db::DbValue{parentSqlId};
                }
                break;
            case SystemColumnKind::IliTid:
            case SystemColumnKind::TypeDiscriminator:
            case SystemColumnKind::DatasetName:
            case SystemColumnKind::ParentAttribute:
            case SystemColumnKind::ParentType:
            case SystemColumnKind::ReferenceOrder:
                unsupported(structure, "system column kind in structure "
                                       "table",
                            "not produced by the smart2-v1 profile");
            }
        } else if (const auto* propertySource =
                       std::get_if<PropertyColumnSource>(&source)) {
            const mapping::ScalarMapping* scalar =
                findScalarMapping(catalog_, mapping.table,
                                  propertySource->path);
            if (scalar == nullptr) {
                transferError("structure column without scalar mapping",
                              structure);
            }
            const std::string name = propertyIomName(propertySource->path);
            if (structure.valueCount(name) > 1) {
                transferError("multi-valued value on scalar property '" +
                                  name + "'",
                              structure);
            }
            const auto lexical = structure.primitive(name);
            if (lexical.has_value()) {
                value = codec_.decodePrimitive(*lexical, *scalar);
            }
        } else if (const auto* referenceSource =
                       std::get_if<mapping::ReferenceColumnSource>(&source)) {
            const mapping::ReferenceMapping* reference =
                rowenc::findReferenceMapping(catalog_, mapping.table,
                                             column.id);
            if (reference == nullptr) {
                transferError("reference column without reference "
                              "mapping",
                              structure);
            }
            const std::string name =
                rowenc::propertyShortName(reference->property.value);
            if (structure.valueCount(name) > 1) {
                transferError("multi-valued value on reference property '" +
                                  name + "'",
                              structure);
            }
            if (structure.valueCount(name) == 1) {
                const auto referenceObject = structure.object(name, 0);
                if (!referenceObject.has_value() ||
                    !referenceObject->isReference()) {
                    transferError("reference value is not a reference "
                                  "object",
                                  structure);
                }
                value = rowenc::bindReference(
                    *referenceObject, *reference, mapping.table, column.id,
                    rowId, context, identities_, deferred_, structure);
            }
        } else if (std::holds_alternative<mapping::GeometryColumnSource>(
                       source)) {
            unsupported(structure, "geometry columns in structures",
                        "phase-6 sub-step 6i");
        }
        mutation.values.emplace_back(column.id, std::move(value));
    }
    out.push_back(std::move(mutation));

    // Nested structures and collections owned by this structure row.
    const CollectionRowEncoder collections(catalog_, codec_, idGenerator_,
                                           identities_, deferred_);
    for (const mapping::PropertyMapping& property :
         catalog_.relationalModel().properties()) {
        if (const auto* nested =
                std::get_if<mapping::StructureMapping>(&property)) {
            if (nested->parent.parentTable == mapping.table) {
                encode(structure, *nested, rowId, context, out);
            }
        } else if (const auto* collection =
                       std::get_if<mapping::CollectionMapping>(&property)) {
            // A collection belongs to this structure when the property's
            // owner class is the structure class of this table.
            if (!table.mappedClass.has_value()) {
                continue;
            }
            const std::string ownerFqn =
                table.mappedClass->value + ".";
            if (collection->property.value.rfind(ownerFqn, 0) == 0) {
                collections.encode(structure, *collection, rowId, context,
                                   out);
            }
        }
    }
}

} // namespace transfer
} // namespace ili2db
