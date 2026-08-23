#include "PassHelpers.h"
#include "PlannerState.h"

#include "ili2db/model/ModelView.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace ili2db {
namespace mapping {

// ---------------------------------------------------------------------------
// ClassTablePlanningPass: one table per concrete class (smart2: strategy
// NewAndSubclass) and per non-lightweight association. Abstract classes
// (Subclass) and lightweight associations (embedded) get no table; their
// properties live in the tables of the concrete descendants / containers.
// ---------------------------------------------------------------------------
void ClassTablePlanningPass::run(PlannerState& state) {
    // Deterministic order: sorted class FQNs.
    std::vector<std::string> orderedClasses;
    for (const auto& entry : state.classPlans) {
        orderedClasses.push_back(entry.first);
    }
    std::sort(orderedClasses.begin(), orderedClasses.end());

    for (const std::string& classFqn : orderedClasses) {
        ClassPlan& plan = state.classPlans.at(classFqn);
        if (plan.strategy != ClassStorageStrategy::NewAndSubclass) {
            continue;  // abstract (Subclass) or embedded association
        }

        TableMapping table;
        table.id = TableId(classFqn);
        table.kind = plan.info.kind == model::ClassKind::Association
                         ? TableKind::Association
                         : TableKind::Object;
        table.mappedClass = model::ClassId(classFqn);
        table.sqlName = state.registry.allocateTable(
            state.policy.tableNameCandidates(plan.info), classFqn);

        addSystemColumns(state, table);
        if (plan.multipleTypes) {
            addTypeDiscriminatorColumn(state, table);
        }
        // T_Ili_Tid on object tables (not associations) with a topic OID.
        if (plan.info.kind == model::ClassKind::Class &&
            state.options.persistTransferIds) {
            const model::OidInfo oid =
                state.view.oidInfo(model::ClassId(classFqn));
            if (oid.domain.has_value()) {
                addIliTidColumn(state, table, oid);
                OidMapping oidMapping;
                oidMapping.column = ColumnId(columnIdValue(
                    table.id.value, std::string(kColumnIliTid)));
                oidMapping.domain = oid.domain;
                oidMapping.uuid = oid.uuid;
                plan.oid = std::move(oidMapping);
            }
        }

        plan.table = table.id;
        state.tables.push_back(std::move(table));
        // The ClassMapping (with its property list) is appended by
        // PropertyPlanningPass in deterministic class order.
    }
}

} // namespace mapping
} // namespace ili2db
