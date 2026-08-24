#pragma once

// Internal helpers shared by the row encoders. Private to src/transfer.

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/PropertyPath.h"
#include "ili2db/transfer/DeferredReferenceQueue.h"
#include "ili2db/transfer/IdentityMap.h"
#include "ili2db/transfer/ImportTypes.h"

#include "iox/IomObject.h"

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace ili2db {
namespace transfer {
namespace rowenc {

[[noreturn]] inline void transferError(const std::string& message,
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

[[noreturn]] inline void unsupported(const iox::IomObject& object,
                                     const std::string& feature,
                                     const std::string& planned) {
    transferError("unsupported import feature: " + feature +
                      " (planned: " + planned + ")",
                  object);
}

/// Property name as used in IOM attributes: last segment of the FQN.
inline std::string propertyIomName(const mapping::PropertyPath& path) {
    for (auto segment = path.segments.rbegin();
         segment != path.segments.rend(); ++segment) {
        if (segment->kind == mapping::PathSegmentKind::Property) {
            const std::string& fqn = segment->property.value;
            const std::size_t dot = fqn.find_last_of('.');
            return dot == std::string::npos ? fqn : fqn.substr(dot + 1);
        }
    }
    return {};
}

/// Short attribute name of a property id (for Structure/Collection
/// mappings whose path is implicit).
inline std::string propertyShortName(std::string_view propertyFqn) {
    const std::size_t dot = propertyFqn.find_last_of('.');
    return dot == std::string_view::npos ? std::string(propertyFqn)
                                         : std::string(propertyFqn.substr(dot + 1));
}

inline const mapping::ScalarMapping* findScalarMapping(
    const mapping::MappingCatalog& catalog, mapping::TableId table,
    const mapping::PropertyPath& path) {
    for (const mapping::PropertyMapping& property :
         catalog.relationalModel().properties()) {
        const auto* scalar =
            std::get_if<mapping::ScalarMapping>(&property);
        if (scalar != nullptr && scalar->table == table &&
            scalar->path == path) {
            return scalar;
        }
    }
    return nullptr;
}

inline const mapping::ReferenceMapping* findReferenceMapping(
    const mapping::MappingCatalog& catalog, mapping::TableId table,
    mapping::ColumnId column) {
    for (const mapping::PropertyMapping& candidate :
         catalog.relationalModel().properties()) {
        const auto* reference =
            std::get_if<mapping::ReferenceMapping>(&candidate);
        // ReferenceColumnSource carries no property id (planner artifact);
        // the value column id is the precise link.
        if (reference != nullptr && reference->sourceTable == table &&
            reference->valueColumn == column) {
            return reference;
        }
    }
    return nullptr;
}

inline const mapping::ReferenceMapping* findReferenceMappingByOrderColumn(
    const mapping::MappingCatalog& catalog, mapping::TableId table,
    mapping::ColumnId orderColumn) {
    for (const mapping::PropertyMapping& candidate :
         catalog.relationalModel().properties()) {
        const auto* reference =
            std::get_if<mapping::ReferenceMapping>(&candidate);
        if (reference != nullptr && reference->sourceTable == table &&
            reference->orderColumn.has_value() &&
            *reference->orderColumn == orderColumn) {
            return reference;
        }
    }
    return nullptr;
}

/// Resolves an internal reference object against the identity map; when
/// the target is unknown a DeferredReference is queued and NULL bound
/// (patched later, 04 §13.2). External references store the TID text.
inline db::DbValue bindReference(
    const iox::IomObject& referenceObject,
    const mapping::ReferenceMapping& mapping, mapping::TableId table,
    mapping::ColumnId column, std::int64_t sourceSqlId,
    const ImportContext& context, const IdentityMap& identities,
    DeferredReferenceQueue& deferred, const iox::IomObject& owner) {
    if (mapping.external) {
        return db::DbValue{referenceObject.reference().targetOid.value_or(
            std::string())};
    }
    const auto targetOid = referenceObject.reference().targetOid;
    if (!targetOid.has_value()) {
        transferError("internal reference without TID", owner);
    }
    IdentityKey key;
    key.basketId = referenceObject.reference().targetBasketId.has_value()
                       ? referenceObject.reference().targetBasketId
                       : std::optional<std::string>(context.basketId);
    key.iliTid = *targetOid;
    const auto target = identities.find(key);
    if (target.has_value()) {
        return db::DbValue{target->sqlId};
    }
    DeferredReference pending;
    pending.table = table;
    pending.column = column;
    pending.sourceSqlId = sourceSqlId;
    pending.target = std::move(key);
    pending.referenceMapping = mapping.id;
    deferred.add(std::move(pending));
    return db::DbValue{db::Null{}};
}

} // namespace rowenc
} // namespace transfer
} // namespace ili2db
