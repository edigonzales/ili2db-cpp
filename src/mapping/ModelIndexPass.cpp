#include "PlannerState.h"

#include "ili2db/core/Error.h"
#include "ili2db/model/ModelView.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace ili2db {
namespace mapping {
namespace {

using model::ClassId;
using model::ClassInfo;
using model::ClassKind;
using model::PropertyId;
using model::PropertyInfo;
using model::PropertyKind;

bool isLightweightAssociation(const PlannerState& state, const ClassId& id) {
    const ClassInfo info = state.view.classInfo(id);
    if (info.kind != ClassKind::Association) {
        return false;
    }
    const auto declared = state.view.declaredProperties(id);
    std::vector<const PropertyInfo*> roles;
    bool hasAttributes = false;
    std::vector<PropertyInfo> infos;
    for (const PropertyId& propertyId : declared) {
        infos.push_back(state.view.propertyInfo(propertyId));
    }
    for (const PropertyInfo& property : infos) {
        if (property.kind == PropertyKind::Role) {
            roles.push_back(&property);
        } else if (!property.transient) {
            hasAttributes = true;
        }
    }
    // Associations with own attributes always get their own table
    // (04 §14.2, Java oracle verified): embedding would silently drop
    // the attributes.
    if (hasAttributes) {
        return false;
    }
    if (roles.size() > 2U) {
        return false;
    }
    if (roles.size() < 2U) {
        return true;
    }
    const auto maximum = [](const PropertyInfo& role) {
        return role.multiplicity.max;
    };
    const bool firstExactlyOne =
        roles[0]->multiplicity.min == 1 &&
        maximum(*roles[0]).has_value() && *maximum(*roles[0]) == 1;
    const bool secondExactlyOne =
        roles[1]->multiplicity.min == 1 &&
        maximum(*roles[1]).has_value() && *maximum(*roles[1]) == 1;
    if (firstExactlyOne || secondExactlyOne) {
        return true;
    }
    const auto multi = [&maximum](const PropertyInfo* role) {
        return !maximum(*role).has_value() || *maximum(*role) > 1;
    };
    return !multi(roles[0]) || !multi(roles[1]);
}

/// Java smart2 rule (Viewable2TableMapper.doSmart2):
/// abstract -> Subclass, concrete -> NewAndSubclass, lightweight
/// associations -> embedded.
void classify(PlannerState& state, const ClassId& id) {
    const ClassInfo info = state.view.classInfo(id);
    ClassPlan plan;
    plan.info = info;

    if (info.kind == ClassKind::Association) {
        if (isLightweightAssociation(state, id)) {
            plan.lightweightAssociation = true;
            // Java rule: exactly one role is embedded — the first role
            // (declaration order) with maximum cardinality 1 — into the
            // class of the opposite role.
            for (const PropertyId& propertyId :
                 state.view.declaredProperties(id)) {
                const PropertyInfo property =
                    state.view.propertyInfo(propertyId);
                if (property.kind != PropertyKind::Role) {
                    continue;
                }
                const bool maxOne =
                    property.multiplicity.max.has_value() &&
                    *property.multiplicity.max <= 1;
                if (!maxOne) {
                    continue;
                }
                plan.embeddedRole = property.id;
                // Opposite role: the other role of this binary association.
                for (const PropertyId& otherId :
                     state.view.declaredProperties(id)) {
                    if (otherId == property.id) {
                        continue;
                    }
                    const PropertyInfo other =
                        state.view.propertyInfo(otherId);
                    if (other.kind != PropertyKind::Role) {
                        continue;
                    }
                    const auto* otherType = std::get_if<model::ReferenceInfo>(
                        &other.type.value);
                    if (otherType != nullptr &&
                        !otherType->targetClasses.empty()) {
                        plan.embeddedRoleContainer =
                            otherType->targetClasses.front();
                    }
                }
                break;
            }
        } else if (info.abstract) {
            plan.strategy = ClassStorageStrategy::Subclass;
        } else {
            plan.strategy = ClassStorageStrategy::NewAndSubclass;
        }
    } else {
        plan.strategy = info.abstract ? ClassStorageStrategy::Subclass
                                      : ClassStorageStrategy::NewAndSubclass;
    }
    state.classPlans.emplace(info.qualifiedName, std::move(plan));
}

/// Transitive concrete descendants of a class (for abstract classes: the
/// classes whose tables store its instances).
void collectDescendants(PlannerState& state, const ClassId& id) {
    std::vector<ClassId> descendants;
    std::set<std::string> seen;
    std::function<void(const ClassId&)> addConcrete;
    addConcrete = [&](const ClassId& current) {
        const ClassInfo info = state.view.classInfo(current);
        if (!info.abstract && info.kind != ClassKind::Association) {
            if (seen.insert(current.value).second) {
                descendants.push_back(current);
            }
        }
        for (const ClassId& sub : info.directSubclasses) {
            addConcrete(sub);
        }
    };
    addConcrete(id);
    std::sort(descendants.begin(), descendants.end());
    state.classPlans.at(id.value).concreteDescendants =
        std::move(descendants);
}

/// Java multiple-types predicates (default smart2 yields false everywhere,
/// but the mechanism is part of the profile).
bool hasAnyConcreteBaseWithSubclass(PlannerState& state, const ClassId& id) {
    std::optional<ClassId> base = state.view.classInfo(id).baseClass;
    while (base.has_value()) {
        const auto& plan = state.classPlans.at(base->value);
        if (!plan.info.abstract && plan.info.kind == ClassKind::Class &&
            plan.strategy == ClassStorageStrategy::Subclass) {
            return true;
        }
        base = plan.info.baseClass;
    }
    return false;
}

bool hasAnyConcreteExtensionWithoutNewClass(PlannerState& state,
                                            const ClassId& id) {
    const ClassInfo info = state.view.classInfo(id);
    for (const ClassId& sub : info.directSubclasses) {
        const ClassInfo subInfo = state.view.classInfo(sub);
        const auto& subPlan = state.classPlans.at(sub.value);
        if (!subInfo.abstract && subInfo.kind == ClassKind::Class &&
            subPlan.strategy != ClassStorageStrategy::NewClass &&
            subPlan.strategy != ClassStorageStrategy::NewAndSubclass) {
            return true;
        }
    }
    return false;
}

bool hasAnyConcreteExtension(PlannerState& state, const ClassId& id) {
    const ClassInfo info = state.view.classInfo(id);
    for (const ClassId& sub : info.directSubclasses) {
        const ClassInfo subInfo = state.view.classInfo(sub);
        if (!subInfo.abstract && subInfo.kind == ClassKind::Class) {
            return true;
        }
    }
    return false;
}

} // namespace

// ---------------------------------------------------------------------------
// ModelIndexPass: collect classes, validate profile preconditions, classify
// inheritance strategies.
// ---------------------------------------------------------------------------
void ModelIndexPass::run(PlannerState& state) {
        const MappingOptions& options = state.options;
        if (options.profile != kSupportedProfile) {
            ErrorContext context;
            throw Ili2dbError(
                ErrorCode::UnsupportedMappingProfile,
                "mapping profile '" + options.profile +
                    "' is not supported; expected '" + kSupportedProfile +
                    "'",
                std::move(context));
        }
        if (options.inheritance != InheritanceProfile::Smart2V1) {
            throw Ili2dbError(
                ErrorCode::UnsupportedMappingProfile,
                "only the Smart2V1 inheritance profile is supported");
        }
        if (options.arcs != ArcStorage::PreserveCurves) {
            throw Ili2dbError(
                ErrorCode::UnsupportedMappingProfile,
                "arc stroking is not part of the MVP profile; arcs are "
                "preserved losslessly");
        }
        if (options.arcTolerance.has_value()) {
            throw Ili2dbError(
                ErrorCode::UnsupportedMappingProfile,
                "arcTolerance requires the (unsupported) stroke mode");
        }

        for (const ClassId& id : state.view.classes()) {
            const ClassInfo info = state.view.classInfo(id);
            if (info.model.value == kImplicitBaseModel) {
                continue;
            }
            if (info.kind == ClassKind::View) {
                throwUnsupported(info, nullptr, "a transferable view",
                                 "planned for a later phase");
            }
            if (info.kind == ClassKind::Structure) {
                // Structures get tables only through structure attributes;
                // unused structures are never mapped.
                continue;
            }
            if (info.kind == ClassKind::Association &&
                info.baseClass.has_value()) {
                throwUnsupported(info, nullptr,
                                 "association inheritance",
                                 "not part of the smart2-v1 profile");
            }
            classify(state, id);
        }

        // Transitive descendants and multiple-type classification.
        for (auto& entry : state.classPlans) {
            collectDescendants(state, ClassId(entry.first));
        }
        for (auto& entry : state.classPlans) {
            ClassPlan& plan = entry.second;
            if (plan.strategy != ClassStorageStrategy::NewAndSubclass &&
                plan.strategy != ClassStorageStrategy::NewClass) {
                continue;
            }
            const ClassId id(entry.first);
            if (plan.info.baseClass.has_value() &&
                state.classPlans.at(plan.info.baseClass->value).strategy ==
                    ClassStorageStrategy::NewClass) {
                plan.multipleTypes = false;  // base holds the discriminator
            } else if (hasAnyConcreteBaseWithSubclass(state, id)) {
                plan.multipleTypes = true;
            } else if (plan.strategy == ClassStorageStrategy::NewClass &&
                       hasAnyConcreteExtension(state, id)) {
                plan.multipleTypes = true;
            } else if (hasAnyConcreteExtensionWithoutNewClass(state, id)) {
                plan.multipleTypes = true;
            }
        }
    }

} // namespace mapping
} // namespace ili2db
