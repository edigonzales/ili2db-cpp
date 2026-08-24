#include "ili2db/transfer/AssociationRowEncoder.h"

#include "RowEncoderSupport.h"
#include "ili2db/transfer/IdGenerator.h"

#include "ili2db/mapping/Column.h"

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
using rowenc::bindReference;
using rowenc::findReferenceMapping;
using rowenc::findScalarMapping;
using rowenc::propertyIomName;
using rowenc::propertyShortName;
using rowenc::transferError;
using rowenc::unsupported;

} // namespace

AssociationRowEncoder::AssociationRowEncoder(
    const mapping::MappingCatalog& catalog, const ValueCodec& codec,
    IdGenerator& idGenerator, const IdentityMap& identities,
    DeferredReferenceQueue& deferred)
    : catalog_(catalog),
      codec_(codec),
      idGenerator_(idGenerator),
      identities_(identities),
      deferred_(deferred) {}

void AssociationRowEncoder::encode(
    const iox::IomObject& container,
    const mapping::ClassMapping& association,
    const ObjectIdentity& containerIdentity,
    const ImportContext& context,
    std::vector<RowMutation>& out) const {
    const std::string& fqn = association.classId.value;
    const std::string local =
        fqn.substr(fqn.find_last_of('.') + 1);

    // The container carries the association payload under the association
    // FQN (XTF 2.3) or its local name (XTF 2.4 namespaces).
    std::string attribute;
    if (container.valueCount(fqn) > 0) {
        attribute = fqn;
    } else if (container.valueCount(local) > 0) {
        attribute = local;
    } else {
        return;
    }

    const TableMapping& table = catalog_.table(association.mainTable);
    if (container.valueCount(attribute) == 0) {
        return;
    }
    const auto firstMember = container.object(attribute, 0);
    if (!firstMember.has_value()) {
        return;
    }
    // Two payload shapes exist (pinned reader baseline):
    //  - instance-shaped: one object tagged with the association class,
    //    carrying the reference and the attributes (writer shape)
    //  - member-flattened: one object per member, the first carrying the
    //    reference and its value in "text"
    iox::IomObject payload;
    iox::ReferenceInfo payloadReference;
    const std::string firstTag = firstMember->tag().interlisName();
    const bool instanceShaped =
        container.valueCount(attribute) == 1 &&
        (firstTag == association.classId.value ||
         firstTag == propertyShortName(association.classId.value));
    if (instanceShaped) {
        payload = *firstMember;
        if (firstMember->isReference()) {
            payloadReference = firstMember->reference();
        }
    } else {
        if (!firstMember->isReference()) {
            transferError("embedded association value must carry a "
                          "REF attribute",
                          container);
        }
        payloadReference = firstMember->reference();
        payload = rowenc::buildInstance(container, attribute,
                                        association.classId.value);
    }
    const std::int64_t rowId = idGenerator_.nextId();

    RowMutation mutation;
    mutation.table = association.mainTable;
    for (const ColumnMapping& column : table.columns) {
        db::DbValue value = db::Null{};
        const ColumnSource& source = column.source;
        if (const auto* system =
                std::get_if<SystemColumnSource>(&source)) {
            switch (system->kind) {
            case SystemColumnKind::InternalId:
                value = db::DbValue{rowId};
                break;
            case SystemColumnKind::BasketId:
                value = db::DbValue{context.basketSqlId};
                break;
            case SystemColumnKind::IliTid:
            case SystemColumnKind::TypeDiscriminator:
            case SystemColumnKind::Sequence:
            case SystemColumnKind::ParentId:
            case SystemColumnKind::ParentAttribute:
            case SystemColumnKind::ParentType:
            case SystemColumnKind::ReferenceOrder:
            case SystemColumnKind::DatasetName:
                unsupported(container,
                            "system column kind in association table",
                            "not produced by the smart2-v1 profile");
            }
        } else if (const auto* propertySource =
                       std::get_if<PropertyColumnSource>(&source)) {
            const mapping::ScalarMapping* scalar = findScalarMapping(
                catalog_, association.mainTable,
                propertySource->path);
            if (scalar == nullptr) {
                transferError("association attribute column without "
                              "scalar mapping",
                              container);
            }
            const std::string name =
                propertyIomName(propertySource->path);
            if (payload.valueCount(name) > 1) {
                transferError("multi-valued association attribute '" +
                                  name + "'",
                              container);
            }
            const auto lexical = payload.primitive(name);
            if (lexical.has_value()) {
                value = codec_.decodePrimitive(*lexical, *scalar);
            }
        } else if (const auto* referenceSource =
                       std::get_if<mapping::ReferenceColumnSource>(
                           &source)) {
            const mapping::ReferenceMapping* reference =
                findReferenceMapping(catalog_, association.mainTable,
                                     column.id);
            if (reference == nullptr) {
                transferError("association role column without "
                              "reference mapping",
                              container);
            }
            // The embedded role points back to the container object;
            // every other role resolves through the REF payload.
            bool embeddedRole = false;
            for (const mapping::ReferenceTarget& target :
                 reference->targets) {
                if (target.classId == containerIdentity.concreteClass) {
                    embeddedRole = true;
                    break;
                }
            }
            if (embeddedRole) {
                value = db::DbValue{containerIdentity.sqlId};
            } else {
                value = rowenc::bindReference(
                    payloadReference, *reference, association.mainTable,
                    column.id, rowId, context, identities_, deferred_,
                    container);
            }
        } else if (std::holds_alternative<
                       mapping::GeometryColumnSource>(source)) {
            unsupported(container, "geometry columns in associations",
                        "phase-6 sub-step 6i");
        }
        mutation.values.emplace_back(column.id, std::move(value));
    }
    out.push_back(std::move(mutation));
}

} // namespace transfer
} // namespace ili2db
