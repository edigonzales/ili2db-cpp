#include "ili2db/transfer/CollectionRowEncoder.h"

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
using mapping::SystemColumnKind;
using mapping::SystemColumnSource;
using rowenc::propertyShortName;
using rowenc::transferError;
using rowenc::unsupported;

} // namespace

CollectionRowEncoder::CollectionRowEncoder(
    const mapping::MappingCatalog& catalog, const ValueCodec& codec,
    IdGenerator& idGenerator, const IdentityMap& identities,
    DeferredReferenceQueue& deferred)
    : catalog_(catalog),
      codec_(codec),
      idGenerator_(idGenerator),
      identities_(identities),
      deferred_(deferred) {}

void CollectionRowEncoder::encode(
    const iox::IomObject& owner, const mapping::CollectionMapping& mapping,
    std::int64_t parentSqlId, const ImportContext& context,
    std::vector<RowMutation>& out) const {
    const std::string name = propertyShortName(mapping.property.value);
    const std::size_t count = owner.valueCount(name);
    const mapping::TableMapping& table = catalog_.table(mapping.table);
    for (std::size_t index = 0; index < count; ++index) {
        RowMutation mutation;
        mutation.table = mapping.table;
        const std::int64_t rowId = idGenerator_.nextId();

        for (const ColumnMapping& column : table.columns) {
            db::DbValue value = db::Null{};
            if (const auto* system =
                    std::get_if<SystemColumnSource>(&column.source)) {
                switch (system->kind) {
                case SystemColumnKind::InternalId:
                    value = db::DbValue{rowId};
                    break;
                case SystemColumnKind::ParentId:
                    value = db::DbValue{parentSqlId};
                    break;
                case SystemColumnKind::BasketId:
                    value = db::DbValue{context.basketSqlId};
                    break;
                case SystemColumnKind::Sequence:
                    if (mapping.ordered) {
                        value = db::DbValue{
                            static_cast<std::int64_t>(index)};
                    }
                    break;
                default:
                    unsupported(owner,
                                "system column kind in collection table",
                                "not produced by the smart2-v1 profile");
                }
            } else if (column.id == mapping.valueColumn) {
                if (mapping.referenceValues) {
                    // 2.4 LIST/BAG OF REFERENCE TO: the value is a
                    // reference object.
                    const auto referenceObject =
                        owner.object(name, index);
                    if (!referenceObject.has_value() ||
                        !referenceObject->isReference()) {
                        transferError("collection reference value is not "
                                      "a reference object",
                                      owner);
                    }
                    if (column.logicalKind ==
                        mapping::LogicalColumnKind::Int64) {
                        // Internal single-target: resolve TID -> sql id.
                        if (mapping.externalReferenceValues) {
                            unsupported(owner,
                                        "external reference collections "
                                        "stored as internal ids",
                                        "a later profile revision");
                        }
                        const auto targetOid =
                            referenceObject->reference().targetOid;
                        if (!targetOid.has_value()) {
                            transferError("collection reference without "
                                          "TID",
                                          owner);
                        }
                        IdentityKey key;
                        key.basketId =
                            referenceObject->reference().targetBasketId
                                .has_value()
                                ? referenceObject->reference().targetBasketId
                                : std::optional<std::string>(
                                      context.basketId);
                        key.iliTid = *targetOid;
                        const auto target = identities_.find(key);
                        if (target.has_value()) {
                            value = db::DbValue{target->sqlId};
                        } else {
                            DeferredReference pending;
                            pending.table = mapping.table;
                            pending.column = mapping.valueColumn;
                            pending.sourceSqlId = rowId;
                            pending.target = std::move(key);
                            pending.referenceMapping = mapping.id;
                            deferred_.add(std::move(pending));
                        }
                    } else {
                        // Lexical TID storage (multi-target/external).
                        value = db::DbValue{
                            referenceObject->reference()
                                .targetOid.value_or(std::string())};
                    }
                } else {
                    const auto lexical = owner.primitive(name, index);
                    if (lexical.has_value()) {
                        value = codec_.decodeColumn(*lexical, column);
                    }
                }
            } else {
                transferError("unexpected column in collection table",
                              owner);
            }
            mutation.values.emplace_back(column.id, std::move(value));
        }
        out.push_back(std::move(mutation));
    }
}

} // namespace transfer
} // namespace ili2db
