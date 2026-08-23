#include "PassHelpers.h"
#include "PlannerState.h"

#include "ili2db/core/Error.h"
#include "ili2db/model/ModelView.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace mapping {

// Forward declarations of the sub-planners (defined in their own files).
void planStructureProperty(PlannerState& state, TableMapping& parentTable,
                           const model::ClassInfo& owner,
                           const model::PropertyInfo& property,
                           const model::CollectionTypeInfo& collection,
                           std::vector<PropertyMappingId>& out);
void planCollectionProperty(PlannerState& state, TableMapping& parentTable,
                            const model::ClassInfo& owner,
                            const model::PropertyInfo& property,
                            const model::CollectionTypeInfo& collection,
                            std::vector<PropertyMappingId>& out);
void planReferenceProperty(PlannerState& state, TableMapping& table,
                           const model::ClassInfo& owner,
                           const model::PropertyInfo& property,
                           std::vector<PropertyMappingId>& out);
void planRoleProperty(PlannerState& state, TableMapping& table,
                      const model::PropertyInfo& role,
                      bool oppositeOrdered, bool roleNotNull,
                      std::vector<PropertyMappingId>& out);

namespace {

using model::ClassId;
using model::ClassInfo;
using model::PropertyId;
using model::PropertyInfo;
using model::ScalarKind;
using model::ScalarTypeInfo;

/// The properties whose storage lives in the class's own table (smart2,
/// Java doSmart2 rule): own declared attributes first, then the attributes
/// of ALL ancestors (direct parent upward; attributes are duplicated into
/// every descendant table). Attributes of NewClass/Superclass bases are
/// excluded, but those strategies never occur in the default profile.
/// Own roles of non-lightweight associations and the embedded role of
/// lightweight associations follow.
std::vector<PropertyId> storageProperties(const PlannerState& state,
                                          const ClassPlan& plan) {
    const model::ClassId classId(plan.info.qualifiedName);
    std::vector<PropertyId> ownAttributes;
    std::vector<PropertyId> inheritedAttributes;
    std::vector<PropertyId> roles;
    const auto addDeclaredAttributes = [&](const model::ClassId& owner,
                                           std::vector<PropertyId>& out) {
        for (const PropertyId& propertyId :
             state.view.declaredProperties(owner)) {
            const PropertyInfo property =
                state.view.propertyInfo(propertyId);
            if (property.kind != model::PropertyKind::Attribute ||
                property.transient) {
                continue;
            }
            out.push_back(propertyId);
        }
    };
    addDeclaredAttributes(classId, ownAttributes);
    // Ancestors from the direct parent upward (Java copy order).
    std::vector<model::ClassId> chain =
        state.view.inheritanceChain(classId);
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        if (*it == classId) {
            continue;
        }
        const ClassInfo ancestor = state.view.classInfo(*it);
        if (ancestor.kind != model::ClassKind::Class) {
            continue;
        }
        const auto ancestorPlan = state.classPlans.find(it->value);
        if (ancestorPlan != state.classPlans.end() &&
            (ancestorPlan->second.strategy == ClassStorageStrategy::NewClass ||
             ancestorPlan->second.strategy ==
                 ClassStorageStrategy::Superclass)) {
            continue;  // not copied (never occurs in the default profile)
        }
        addDeclaredAttributes(*it, inheritedAttributes);
    }
    for (const PropertyId& propertyId :
         state.view.transferProperties(classId)) {
        const PropertyInfo property = state.view.propertyInfo(propertyId);
        if (property.kind != model::PropertyKind::Role) {
            continue;
        }
        const auto ownerPlan = state.classPlans.find(property.owner.value);
        if (ownerPlan == state.classPlans.end()) {
            continue;
        }
        if (ownerPlan->second.lightweightAssociation) {
            // Java rule: only the single embedded role is stored,
            // in the container class (opposite role's destination).
            if (ownerPlan->second.embeddedRole == propertyId &&
                ownerPlan->second.embeddedRoleContainer.has_value() &&
                ownerPlan->second.embeddedRoleContainer->value ==
                    classId.value) {
                roles.push_back(propertyId);
            }
        } else if (property.owner.value == classId.value) {
            // Own role of a non-lightweight association.
            roles.push_back(propertyId);
        }
    }
    std::vector<PropertyId> result;
    result.insert(result.end(), ownAttributes.begin(), ownAttributes.end());
    result.insert(result.end(), inheritedAttributes.begin(),
                  inheritedAttributes.end());
    result.insert(result.end(), roles.begin(), roles.end());
    return result;
}

} // namespace

// ---------------------------------------------------------------------------
// PropertyPlanningPass: dispatch every storage property of every table-
// carrying class; scalar columns live here, structures/collections/
// references delegate to their own planners.
// ---------------------------------------------------------------------------
void PropertyPlanningPass::run(PlannerState& state) {
    std::vector<std::string> orderedClasses;
    for (const auto& entry : state.classPlans) {
        orderedClasses.push_back(entry.first);
    }
    std::sort(orderedClasses.begin(), orderedClasses.end());

    for (const std::string& classFqn : orderedClasses) {
        ClassPlan& plan = state.classPlans.at(classFqn);

        if (plan.lightweightAssociation) {
            continue;  // embedded: no table, no class mapping
        }
        if (!plan.table.has_value()) {
            // Abstract class (Subclass): no own table; its properties are
            // mapped as copies in the concrete descendant tables.
            appendClassMapping(state, plan, TableId{}, {});
            continue;
        }

        TableMapping* table = nullptr;
        for (TableMapping& candidate : state.tables) {
            if (candidate.id == *plan.table) {
                table = &candidate;
            }
        }
        if (table == nullptr) {
            throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                              "missing table for class '" + classFqn + "'");
        }

        std::vector<PropertyMappingId> properties;
        for (const PropertyId& propertyId : storageProperties(state, plan)) {
            // Re-locate the table per property: sub-plans append tables to
            // the state, so stale references must never be reused.
            table = nullptr;
            for (TableMapping& candidate : state.tables) {
                if (candidate.id == *plan.table) {
                    table = &candidate;
                }
            }
            if (table == nullptr) {
                throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                                  "missing table for class '" + classFqn +
                                      "'");
            }
            const PropertyInfo property =
                state.view.propertyInfo(propertyId);
            if (property.kind == model::PropertyKind::Role) {
                // Roles of the class's own association table are NOT NULL
                // (every association row carries all its roles, Java rule);
                // embedded roles are nullable.
                const bool roleNotNull =
                    property.owner.value == classFqn;
                planRoleProperty(state, *table, property,
                                 oppositeRoleOrdered(state, property),
                                 roleNotNull, properties);
                continue;
            }
            if (std::get_if<ScalarTypeInfo>(&property.type.value) !=
                nullptr) {
                planScalarColumn(state, *table, plan.info, property,
                                 properties);
            } else if (const auto* collection =
                           std::get_if<model::CollectionTypeInfo>(
                               &property.type.value)) {
                if (collection->elementType != nullptr &&
                    std::get_if<model::StructureTypeInfo>(
                        &collection->elementType->value) != nullptr) {
                    planStructureProperty(state, *table, plan.info, property,
                                          *collection, properties);
                } else {
                    planCollectionProperty(state, *table, plan.info, property,
                                           *collection, properties);
                }
            } else if (std::get_if<model::ReferenceInfo>(
                           &property.type.value) != nullptr) {
                planReferenceProperty(state, *table, plan.info, property,
                                      properties);
            } else if (std::get_if<model::GeometryInfo>(
                           &property.type.value) != nullptr) {
                planGeometryProperty(state, *table, plan.info, property,
                                     properties);
            } else {
                throwUnsupported(plan.info, &property,
                                 "an unsupported property type",
                                 "not supported by the profile");
            }
        }

        // Finalize the class mapping with the property list.
        appendClassMapping(state, plan, *plan.table, properties);
    }
}

} // namespace mapping
} // namespace ili2db
