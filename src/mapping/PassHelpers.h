#pragma once

// Shared internal helpers for the planning passes. Private to src/mapping.

#include "PlannerState.h"

#include "ili2db/model/Types.h"

namespace ili2db {
namespace mapping {

/// t_id + t_basket on every data table.
void addSystemColumns(PlannerState& state, TableMapping& table);
/// t_seq (nullable) on structure and collection tables.
void addSequenceColumn(PlannerState& state, TableMapping& table);
/// t_type (not null) when a table stores several concrete types.
void addTypeDiscriminatorColumn(PlannerState& state, TableMapping& table);
/// t_ili_tid on object tables with an OID.
void addIliTidColumn(PlannerState& state, TableMapping& table,
                     const model::OidInfo& oid);
/// Appends the ClassMapping for a class.
void appendClassMapping(PlannerState& state, const ClassPlan& plan,
                        TableId tableId,
                        std::vector<PropertyMappingId> properties);

/// Plans a scalar property as a column of the given table plus its
/// ScalarMapping (shared by class and structure planning).
void planScalarColumn(PlannerState& state, TableMapping& table,
                      const model::ClassInfo& owner,
                      const model::PropertyInfo& property,
                      std::vector<PropertyMappingId>& out);

/// Plans a geometry property (phase 4): geometry column in the table, or a
/// secondary geometry table when the backend cannot hold several geometry
/// columns per table.
void planGeometryProperty(PlannerState& state, TableMapping& table,
                          const model::ClassInfo& owner,
                          const model::PropertyInfo& property,
                          std::vector<PropertyMappingId>& out);

/// Logical column kind of a resolved scalar type (shared with collection
/// value columns).
LogicalColumnKind logicalColumnKindOf(const model::ScalarTypeInfo& scalar);

/// Resolves the concrete storage targets of a reference/role property:
/// pairs of (concrete class id, table id). Deterministic, sorted. The
/// expansion is transitive over concrete descendants (polymorphic
/// references); targets without a planned table are skipped.
std::vector<ReferenceTarget> resolveReferenceTargets(
    const PlannerState& state,
    const std::vector<model::ClassId>& declaredTargets);

/// Java rule for ordered roles: a role column carries "<role>_t_seq" when
/// the opposite role of the association is ordered.
bool oppositeRoleOrdered(const PlannerState& state,
                         const model::PropertyInfo& role);

/// The parent column name for a structure/collection attribute: the owner
/// table name plus the attribute name ("person_address").
std::string parentColumnPreferredName(const std::string& parentTableSqlName,
                                      const std::string& propertyName);

} // namespace mapping
} // namespace ili2db
