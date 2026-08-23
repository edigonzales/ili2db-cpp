// MappingPlanner: deterministic model -> relational mapping.
//
// Internal passes work on explicit builder state (AGENTS.md §11):
//
//   ModelIndexPass           collect classes, validate preconditions,
//                            classify smart2 inheritance strategies
//   ClassTablePlanningPass   allocate tables and system columns
//   PropertyPlanningPass     dispatch properties (scalar/structure/
//                            collection/reference/role)
//   MetadataPlanningPass     assemble the metadata plan (3E)
//   MappingValidationPass    invariant checks + freeze
//
// No database connection, no XTF I/O, no static caches. Equal input yields
// byte-identical canonical output.

#include "ili2db/mapping/MappingPlanner.h"

#include "PlannerState.h"
#include "ili2db/mapping/Naming.h"
#include "ili2db/model/ModelView.h"

#include <utility>

namespace ili2db {
namespace mapping {

MappingPlanner::MappingPlanner(const model::ModelView& view,
                               MappingOptions options,
                               BackendCapabilities capabilities)
    : view_(view),
      options_(std::move(options)),
      capabilities_(std::move(capabilities)) {}

RelationalModel MappingPlanner::plan() const {
    PlannerState state{view_,
                       options_,
                       capabilities_,
                       NamingPolicy(options_.naming, capabilities_),
                       NameRegistry(options_.naming, capabilities_),
                       {},
                       {},
                       {},
                       {},
                       {},
                       {}};
    ModelIndexPass::run(state);
    ClassTablePlanningPass::run(state);
    PropertyPlanningPass::run(state);
    MetadataPlanningPass::run(state);
    return MappingValidationPass::run(state);
}

} // namespace mapping
} // namespace ili2db
