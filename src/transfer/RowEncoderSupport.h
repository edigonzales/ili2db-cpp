#pragma once

// Internal helpers shared by the row encoders. Private to src/transfer.

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/PropertyPath.h"
#include "ili2db/transfer/DeferredReferenceQueue.h"
#include "ili2db/transfer/IdentityMap.h"
#include "ili2db/transfer/ImportTypes.h"

#include "iox/IomName.h"
#include "iox/IomObject.h"

#include <optional>
#include <set>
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

/// Short attribute name of any property mapping variant.
inline std::string propertyOf(const mapping::PropertyMapping& property) {
    return std::visit(
        [](const auto& alternative) -> std::string {
            return propertyShortName(alternative.property.value);
        },
        property);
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

inline const mapping::GeometryMapping* findGeometryMapping(
    const mapping::MappingCatalog& catalog, mapping::TableId table,
    mapping::ColumnId column) {
    for (const mapping::PropertyMapping& candidate :
         catalog.relationalModel().properties()) {
        const auto* geometry =
            std::get_if<mapping::GeometryMapping>(&candidate);
        if (geometry != nullptr && geometry->table == table &&
            geometry->column == column) {
            return geometry;
        }
    }
    return nullptr;
}

/// Resolves an internal reference object against the identity map; when
/// the target is unknown a DeferredReference is queued and NULL bound
/// (patched later, 04 §13.2). External references store the TID text.
inline db::DbValue bindReference(
    const iox::ReferenceInfo& info, const mapping::ReferenceMapping& mapping,
    mapping::TableId table, mapping::ColumnId column,
    std::int64_t sourceSqlId, const ImportContext& context,
    const IdentityMap& identities, DeferredReferenceQueue& deferred,
    const iox::IomObject& owner) {
    if (mapping.external) {
        return db::DbValue{info.targetOid.value_or(std::string())};
    }
    if (!info.targetOid.has_value()) {
        transferError("internal reference without TID", owner);
    }
    IdentityKey key;
    key.basketId = info.targetBasketId.has_value()
                       ? info.targetBasketId
                       : std::optional<std::string>(context.basketId);
    key.iliTid = *info.targetOid;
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

/// The pinned iox-cpp reader represents structure attributes in two IOM
/// shapes (observed baseline contract):
///  - ordered (LIST/BAG of structure): one object per instance, tagged
///    with the structure class; members are its attributes.
///  - single (0..1): one object per MEMBER, tagged with the member name;
///    simple members carry a primitive "text" attribute, nested members
///    their own flattened member attributes.
/// Embedded association payloads follow the member shape as well (the
/// first member object additionally carries the reference). This helper
/// normalizes a 0..1 member list into an instance-shaped object so row
/// encoders read members uniformly.
inline iox::IomObject buildInstance(const iox::IomObject& owner,
                                    std::string_view attribute,
                                    std::string_view instanceTag) {
    const iox::IomName tag{std::string(instanceTag)};
    iox::IomObject instance(tag);
    instance.setSourceLocation(owner.sourceLocation());
    const std::size_t count = owner.valueCount(attribute);
    for (std::size_t index = 0; index < count; ++index) {
        const auto member = owner.object(attribute, index);
        if (!member.has_value()) {
            transferError("structure member is not an object", owner);
        }
        const std::string memberName = member->tag().interlisName();
        // Canonical geometry helper objects stay opaque (they are IOM
        // implementation values, not model members).
        {
            std::string upper(memberName);
            for (char& character : upper) {
                if (character >= 'a' && character <= 'z') {
                    character = static_cast<char>(character - 'a' + 'A');
                }
            }
            static const std::set<std::string> geometryTags = {
                "COORD", "ARC", "POLYLINE", "MULTICOORD", "MULTIPOLYLINE",
                "SURFACE", "AREA", "MULTISURFACE", "MULTIAREA"};
            if (geometryTags.count(upper) != 0) {
                instance.appendObject(iox::IomName(memberName), *member);
                continue;
            }
        }
        if (member->isReference()) {
            // A reference member is either a genuine reference attribute
            // (structure member of type REFERENCE) or the first member of
            // an embedded association payload, whose "text" carries the
            // first association attribute value.
            const auto text = member->primitive("text");
            if (text.has_value()) {
                instance.setPrimitive(iox::IomName(memberName),
                                      std::string(*text));
            } else {
                instance.appendObject(iox::IomName(memberName), *member);
            }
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

} // namespace rowenc
} // namespace transfer
} // namespace ili2db
