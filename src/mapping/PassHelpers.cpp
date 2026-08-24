#include "PassHelpers.h"

#include "ili2db/core/Error.h"
#include "ili2db/model/ModelView.h"

#include <algorithm>
#include <set>

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <variant>

namespace ili2db {
namespace mapping {

void addSystemColumns(PlannerState& state, TableMapping& table) {
    auto append = [&](const std::string& sqlName) -> ColumnMapping& {
        ColumnMapping column;
        column.sqlName = state.registry.allocateColumn(
            table.id, sqlName, "system:" + table.id.value);
        column.id = ColumnId(columnIdValue(table.id.value, column.sqlName));
        table.columns.push_back(std::move(column));
        return table.columns.back();
    };
    ColumnMapping& internalId = append(kColumnInternalId);
    internalId.logicalKind = LogicalColumnKind::Int64;
    internalId.source = SystemColumnSource{SystemColumnKind::InternalId};
    internalId.nullable = false;
    internalId.primaryKey = true;
    if (state.options.persistBasket) {
        ColumnMapping& basket = append(kColumnBasket);
        basket.logicalKind = LogicalColumnKind::Int64;
        basket.source = SystemColumnSource{SystemColumnKind::BasketId};
        basket.nullable = false;
    }
}

void addSequenceColumn(PlannerState& state, TableMapping& table) {
    ColumnMapping column;
    column.sqlName = state.registry.allocateColumn(
        table.id, kColumnSequence, "system:" + table.id.value);
    column.id = ColumnId(columnIdValue(table.id.value, column.sqlName));
    column.logicalKind = LogicalColumnKind::Int64;
    column.source = SystemColumnSource{SystemColumnKind::Sequence};
    column.nullable = true;
    table.columns.push_back(std::move(column));
}

void addTypeDiscriminatorColumn(PlannerState& state, TableMapping& table) {
    ColumnMapping column;
    column.sqlName = state.registry.allocateColumn(
        table.id, kColumnTypeDiscriminator, "system:" + table.id.value);
    column.id = ColumnId(columnIdValue(table.id.value, column.sqlName));
    column.logicalKind = LogicalColumnKind::String;
    column.source =
        SystemColumnSource{SystemColumnKind::TypeDiscriminator};
    column.nullable = false;
    table.columns.push_back(std::move(column));
}

void addIliTidColumn(PlannerState& state, TableMapping& table,
                     const model::OidInfo& oid) {
    ColumnMapping column;
    column.sqlName = state.registry.allocateColumn(
        table.id, kColumnIliTid, "system:" + table.id.value);
    column.id = ColumnId(columnIdValue(table.id.value, column.sqlName));
    const bool storeAsUuid = oid.uuid && state.capabilities.supportsNativeUuid;
    column.logicalKind =
        storeAsUuid ? LogicalColumnKind::Uuid : LogicalColumnKind::String;
    column.source = SystemColumnSource{SystemColumnKind::IliTid};
    column.nullable = true;
    table.columns.push_back(std::move(column));
}

void appendClassMapping(PlannerState& state, const ClassPlan& plan,
                        TableId tableId,
                        std::vector<PropertyMappingId> properties) {
    ClassMapping classMapping;
    classMapping.classId = model::ClassId(plan.info.qualifiedName);
    classMapping.mainTable = tableId;
    classMapping.inheritance.classId = classMapping.classId;
    classMapping.inheritance.strategy = plan.strategy;
    classMapping.inheritance.baseClass = plan.info.baseClass;
    if (!tableId.value.empty()) {
        classMapping.inheritance.tableChain.push_back(tableId);
    }
    if (plan.multipleTypes) {
        classMapping.inheritance.discriminatorValue = plan.info.name;
    }
    classMapping.oid = plan.oid;
    classMapping.properties = std::move(properties);
    classMapping.topLevelTransferable =
        plan.strategy == ClassStorageStrategy::NewAndSubclass;
    classMapping.embeddedRole = plan.embeddedRole;
    state.classMappings.push_back(std::move(classMapping));
}

std::vector<ReferenceTarget> resolveReferenceTargets(
    const PlannerState& state,
    const std::vector<model::ClassId>& declaredTargets) {
    std::vector<ReferenceTarget> result;
    std::set<std::string> seen;
    for (const model::ClassId& declared : declaredTargets) {
        const auto entry = state.classPlans.find(declared.value);
        if (entry == state.classPlans.end()) {
            continue;
        }
        for (const model::ClassId& concrete :
             entry->second.concreteDescendants) {
            const auto concretePlan =
                state.classPlans.find(concrete.value);
            if (concretePlan == state.classPlans.end() ||
                !concretePlan->second.table.has_value()) {
                continue;
            }
            if (seen.insert(concrete.value).second) {
                result.push_back(
                    ReferenceTarget{concrete, *concretePlan->second.table});
            }
        }
    }
    std::sort(result.begin(), result.end(),
              [](const ReferenceTarget& left, const ReferenceTarget& right) {
                  return left.classId.value < right.classId.value;
              });
    return result;
}

std::string parentColumnPreferredName(const std::string& parentTableSqlName,
                                      const std::string& propertyName) {
    return parentTableSqlName + "_" + propertyName;
}

bool oppositeRoleOrdered(const PlannerState& state,
                         const model::PropertyInfo& role) {
    for (const model::PropertyId& otherId :
         state.view.declaredProperties(role.owner)) {
        if (otherId == role.id) {
            continue;
        }
        const model::PropertyInfo other = state.view.propertyInfo(otherId);
        if (other.kind != model::PropertyKind::Role) {
            continue;
        }
        const auto* reference =
            std::get_if<model::ReferenceInfo>(&other.type.value);
        return reference != nullptr && reference->ordered;
    }
    return false;
}

LogicalColumnKind logicalColumnKindOf(const model::ScalarTypeInfo& scalar) {
    switch (scalar.kind) {
    case model::ScalarKind::Boolean:
        return LogicalColumnKind::Boolean;
    case model::ScalarKind::Integer: {
        constexpr std::int64_t int32Min =
            std::numeric_limits<std::int32_t>::min();
        constexpr std::int64_t int32Max =
            std::numeric_limits<std::int32_t>::max();
        const bool fitsInt32 =
            (!scalar.minInteger.has_value() ||
             *scalar.minInteger >= int32Min) &&
            (!scalar.maxInteger.has_value() ||
             *scalar.maxInteger <= int32Max);
        return fitsInt32 ? LogicalColumnKind::Int32
                         : LogicalColumnKind::Int64;
    }
    case model::ScalarKind::Decimal:
        return LogicalColumnKind::Decimal;
    case model::ScalarKind::Double:
        return LogicalColumnKind::Double;
    case model::ScalarKind::Text:
    case model::ScalarKind::Enumeration:
        return LogicalColumnKind::String;
    case model::ScalarKind::Uuid:
        return LogicalColumnKind::Uuid;
    case model::ScalarKind::Formatted:
        if (scalar.interlisTypeName == "DATE") {
            return LogicalColumnKind::Date;
        }
        if (scalar.interlisTypeName == "TIMEOFDAY") {
            return LogicalColumnKind::Time;
        }
        if (scalar.interlisTypeName == "DATETIME") {
            return LogicalColumnKind::Timestamp;
        }
        return LogicalColumnKind::String;
    case model::ScalarKind::Xml:
        return LogicalColumnKind::Xml;
    case model::ScalarKind::Binary:
        return LogicalColumnKind::Binary;
    case model::ScalarKind::Unknown:
        break;
    }
    throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                      "unresolved scalar kind");
}

void planScalarColumn(PlannerState& state, TableMapping& table,
                      const model::ClassInfo& owner,
                      const model::PropertyInfo& property,
                      std::vector<PropertyMappingId>& out) {
    const auto& scalar =
        std::get<model::ScalarTypeInfo>(property.type.value);

    PropertyPath path;
    PropertyPathSegment segment;
    segment.kind = PathSegmentKind::Property;
    segment.property = property.id;
    path.segments.push_back(std::move(segment));

    ColumnMapping column;
    column.sqlName = state.registry.allocateColumn(
        table.id, state.policy.preferredColumnName(path),
        property.qualifiedName);
    column.id = ColumnId(columnIdValue(table.id.value, column.sqlName));
    column.logicalKind = logicalColumnKindOf(scalar);
    column.source = PropertyColumnSource{path};
    column.nullable = property.multiplicity.min == 0;

    if (scalar.kind == model::ScalarKind::Text && scalar.maxLength) {
        column.maxLength = scalar.maxLength;
    }
    if (scalar.kind == model::ScalarKind::Decimal) {
        if (!scalar.precision.has_value() || !scalar.scale.has_value()) {
            ErrorContext context;
            context.classFqn = owner.qualifiedName;
            context.propertyFqn = property.qualifiedName;
            throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                              "decimal property without precision/scale",
                              std::move(context));
        }
        column.decimal = DecimalSpec{*scalar.precision, *scalar.scale};
    }

    const ColumnId columnId = column.id;
    table.columns.push_back(std::move(column));

    ScalarMapping mapping;
    mapping.id = PropertyMappingId(
        propertyMappingIdValue(property.qualifiedName, table.id.value));
    mapping.property = property.id;
    mapping.path = std::move(path);
    mapping.table = table.id;
    mapping.column = columnId;
    mapping.scalarKind = scalar.kind;
    out.push_back(mapping.id);
    state.propertyMappings.push_back(std::move(mapping));
}

} // namespace mapping
} // namespace ili2db
