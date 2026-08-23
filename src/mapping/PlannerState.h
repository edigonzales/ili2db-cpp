#pragma once

// Internal planner state shared by the mapping passes (AGENTS.md §11:
// passes work on explicit builder state; no static caches). This header is
// private to src/mapping and is never installed.

#include "ili2db/mapping/BackendCapabilities.h"
#include "ili2db/mapping/MappingOptions.h"
#include "ili2db/mapping/Naming.h"
#include "ili2db/mapping/PropertyMapping.h"
#include "ili2db/mapping/RelationalModel.h"
#include "ili2db/mapping/Table.h"

#include "ili2db/model/Ids.h"
#include "ili2db/model/Types.h"

#include <algorithm>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ili2db {
namespace model {
class ModelView;
}

namespace mapping {

constexpr const char* kImplicitBaseModel = "INTERLIS";
constexpr const char* kSupportedProfile = "ili2db-smart2-v1";

constexpr const char* kColumnInternalId = "T_Id";
constexpr const char* kColumnIliTid = "T_Ili_Tid";
constexpr const char* kColumnBasket = "T_basket";
constexpr const char* kColumnSequence = "T_Seq";
constexpr const char* kColumnTypeDiscriminator = "T_Type";

/// Per-class planning classification.
struct ClassPlan final {
    model::ClassInfo info;
    ClassStorageStrategy strategy = ClassStorageStrategy::NewClass;
    bool multipleTypes = false;             // table stores several types
    std::optional<TableId> table;           // own table (nullopt: none)
    std::vector<model::ClassId> concreteDescendants;
    bool lightweightAssociation = false;    // embedded, no table
    std::optional<OidMapping> oid;          // set when T_Ili_Tid exists
    /// Lightweight associations: the single embedded role (the first role
    /// with maximum cardinality 1, Java rule) and the container class
    /// (the opposite role's destination).
    std::optional<model::PropertyId> embeddedRole;
    std::optional<model::ClassId> embeddedRoleContainer;
};

struct PlannerState final {
    const model::ModelView& view;
    MappingOptions options;
    BackendCapabilities capabilities;
    NamingPolicy policy;
    NameRegistry registry;
    std::map<std::string, ClassPlan> classPlans;  // keyed by class FQN
    /// std::deque: pass helpers keep references into this container while
    /// planning adds further tables (no reference invalidation).
    std::deque<TableMapping> tables;
    std::vector<ClassMapping> classMappings;
    std::vector<PropertyMapping> propertyMappings;
    MetadataPlan metadataPlan;
    /// Recursion guard: structure tables currently being planned.
    std::set<std::string> activeStructureTables;
};

/// Throws UnsupportedFeature with model/class/property context.
[[noreturn]] void throwUnsupported(const model::ClassInfo& classInfo,
                                   const model::PropertyInfo* property,
                                   const std::string& feature,
                                   const std::string& planned);

/// Stable property mapping id: property FQN scoped by the owning table
/// (smart2 copies inherited attributes into several tables).
std::string propertyMappingIdValue(const std::string& propertyFqn,
                                   const std::string& tableId);

/// Column id from table id and sql name.
std::string columnIdValue(const std::string& tableId,
                          const std::string& sqlName);

// Internal planning passes (AGENTS.md §11).
struct ModelIndexPass final {
    static void run(PlannerState& state);
};
struct ClassTablePlanningPass final {
    static void run(PlannerState& state);
};
struct PropertyPlanningPass final {
    static void run(PlannerState& state);
};
struct MetadataPlanningPass final {
    static void run(PlannerState& state);
};
struct MappingValidationPass final {
    static RelationalModel run(PlannerState& state);
};

} // namespace mapping
} // namespace ili2db
