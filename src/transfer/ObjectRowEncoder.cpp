#include "ili2db/transfer/ObjectRowEncoder.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/Column.h"
#include "ili2db/mapping/PropertyPath.h"

#include <string>
#include <string_view>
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

[[noreturn]] void transferError(const std::string& message,
                                const iox::IomObject& object) {
    ErrorContext context;
    const auto& location = object.sourceLocation();
    if (!location.sourceName.empty()) {
        context.source = location.sourceName;
        context.line = location.line;
        context.columnNumber = location.column;
    }
    if (object.oid().has_value()) {
        context.iliTid = *object.oid();
    }
    throw Ili2dbError(ErrorCode::TransferError, message,
                      std::move(context));
}

[[noreturn]] void unsupported(const iox::IomObject& object,
                              const std::string& feature,
                              const std::string& planned) {
    transferError("unsupported import feature: " + feature + " (planned: " +
                      planned + ")",
                  object);
}

/// Property name as used in IOM attributes: last segment of the FQN.
std::string propertyIomName(const mapping::PropertyPath& path) {
    for (auto segment = path.segments.rbegin();
         segment != path.segments.rend(); ++segment) {
        if (segment->kind == mapping::PathSegmentKind::Property) {
            const std::string& fqn = segment->property.value;
            const std::size_t dot = fqn.find_last_of('.');
            return dot == std::string::npos ? fqn
                                            : fqn.substr(dot + 1);
        }
    }
    return {};
}

const ScalarMapping* findScalarMapping(
    const mapping::MappingCatalog& catalog, mapping::TableId table,
    const mapping::PropertyPath& path) {
    for (const mapping::PropertyMapping& property :
         catalog.relationalModel().properties()) {
        const auto* scalar = std::get_if<ScalarMapping>(&property);
        if (scalar == nullptr || scalar->table != table) {
            continue;
        }
        if (scalar->path == path) {
            return scalar;
        }
    }
    return nullptr;
}

} // namespace

ObjectRowEncoder::ObjectRowEncoder(
    const mapping::MappingCatalog& catalog, const ValueCodec& codec,
    GeometryBridge& geometryBridge)
    : catalog_(catalog),
      codec_(codec),
      geometryBridge_(geometryBridge) {}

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
    return mutations;
}

} // namespace transfer
} // namespace ili2db
