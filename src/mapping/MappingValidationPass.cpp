#include "PassHelpers.h"
#include "PlannerState.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingValidator.h"
#include "ili2db/mapping/detail/RelationalModelBuilder.h"
#include "ili2db/model/ModelView.h"

#include <set>
#include <string>
#include <utility>
#include <variant>

namespace ili2db {
namespace mapping {

// ---------------------------------------------------------------------------
// MappingValidationPass: freeze the builder state into the immutable
// RelationalModel and run the invariant checks, including the planner-level
// completeness checks that need the ModelView.
// ---------------------------------------------------------------------------
RelationalModel MappingValidationPass::run(PlannerState& state) {
    detail::RelationalModelBuilder builder(kSupportedProfile,
                                           state.capabilities);
    for (TableMapping& table : state.tables) {
        builder.appendTable(std::move(table));
    }
    for (ClassMapping& classMapping : state.classMappings) {
        builder.appendClass(std::move(classMapping));
    }
    for (PropertyMapping& property : state.propertyMappings) {
        builder.appendProperty(std::move(property));
    }
    builder.setMetadataPlan(std::move(state.metadataPlan));
    RelationalModel model = std::move(builder).finish();

    MappingValidator validator;
    validator.validate(model);

    // Planner-level completeness (needs the ModelView):
    // 1. transient properties never carry a mapping;
    // 2. every transfer property of every concrete class is mapped in the
    //    class's table chain (copies for abstract ancestors count).
    for (const ClassMapping& classMapping : model.classes()) {
        const model::ClassInfo classInfo =
            state.view.classInfo(classMapping.classId);
        const auto declared =
            state.view.declaredProperties(classMapping.classId);
        const auto transferred =
            state.view.transferProperties(classMapping.classId);
        std::set<std::string> transferSet;
        for (const model::PropertyId& id : transferred) {
            transferSet.insert(id.value);
        }
        for (const model::PropertyId& id : declared) {
            if (transferSet.count(id.value) != 0) {
                continue;
            }
            const model::PropertyInfo property = state.view.propertyInfo(id);
            if (!property.transient) {
                continue;
            }
            for (const PropertyMapping& mapping : model.properties()) {
                const model::PropertyId mapped = std::visit(
                    [](const auto& entry) { return entry.property; }, mapping);
                if (mapped == id) {
                    ErrorContext context;
                    context.classFqn = classInfo.qualifiedName;
                    context.propertyFqn = property.qualifiedName;
                    throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                                      "transient property carries a mapping",
                                      std::move(context));
                }
            }
        }

        // Concrete classes: every transfer property must be mapped
        // somewhere in the table chain (its own table for smart2).
        if (!classMapping.mainTable.value.empty()) {
            for (const model::PropertyId& id : transferred) {
                const model::PropertyInfo property =
                    state.view.propertyInfo(id);
                if (property.kind == model::PropertyKind::Role) {
                    // Roles of lightweight associations are stored only
                    // when they are the single embedded role (Java rule);
                    // the reverse direction is derived at export time.
                    const auto ownerPlan =
                        state.classPlans.find(property.owner.value);
                    if (ownerPlan != state.classPlans.end() &&
                        ownerPlan->second.lightweightAssociation &&
                        ownerPlan->second.embeddedRole != id) {
                        continue;
                    }
                }
                bool mapped = false;
                for (const PropertyMapping& mapping : model.properties()) {
                    const model::PropertyId candidate = std::visit(
                        [](const auto& entry) { return entry.property; },
                        mapping);
                    mapped = mapped || candidate == id;
                }
                if (!mapped) {
                    ErrorContext context;
                    context.classFqn = classInfo.qualifiedName;
                    context.propertyFqn = id.value;
                    throw Ili2dbError(
                        ErrorCode::MappingInvariantViolation,
                        "transfer property has no mapping",
                        std::move(context));
                }
            }
        }
    }
    return model;
}

} // namespace mapping
} // namespace ili2db
