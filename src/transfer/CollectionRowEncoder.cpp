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
    IdGenerator& idGenerator)
    : catalog_(catalog),
      codec_(codec),
      idGenerator_(idGenerator) {}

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
                const auto lexical = owner.primitive(name, index);
                if (lexical.has_value()) {
                    value = codec_.decodeColumn(*lexical, column);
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
