// MappingPlanner: deterministic model -> relational mapping.
//
// Internal passes work on explicit builder state (AGENTS.md §11):
//
//   ModelIndexPass           collect flat classes, validate preconditions
//   ClassTablePlanningPass   allocate object tables and system columns
//   PropertyPlanningPass     map scalar properties to columns
//   MetadataPlanningPass     assemble the metadata plan
//   MappingValidationPass    invariant checks + freeze
//
// No database connection, no XTF I/O, no static caches. Equal input yields
// byte-identical canonical output.

#include "ili2db/mapping/MappingPlanner.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingValidator.h"
#include "ili2db/mapping/Naming.h"
#include "ili2db/mapping/detail/RelationalModelBuilder.h"
#include "ili2db/model/ModelView.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <utility>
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
using model::ScalarKind;
using model::ScalarTypeInfo;

constexpr const char* kImplicitBaseModel = "INTERLIS";
constexpr const char* kSupportedProfile = "ili2db-smart2-v1";

constexpr const char* kColumnInternalId = "T_Id";
constexpr const char* kColumnIliTid = "T_Ili_Tid";
constexpr const char* kColumnBasket = "T_basket";

struct PlannerState final {
    const model::ModelView& view;
    MappingOptions options;
    BackendCapabilities capabilities;
    NamingPolicy policy;
    NameRegistry registry;
    std::vector<ClassId> flatClasses;
    std::vector<TableMapping> tables;
    std::vector<ClassMapping> classMappings;
    std::vector<PropertyMapping> propertyMappings;
    MetadataPlan metadataPlan;
};

[[noreturn]] void unsupported(const ClassInfo& classInfo,
                              const PropertyInfo* property,
                              const std::string& feature,
                              const std::string& planned) {
    ErrorContext context;
    context.model = classInfo.model.value;
    context.classFqn = classInfo.qualifiedName;
    if (property != nullptr) {
        context.propertyFqn = property->qualifiedName;
    }
    const std::string subject =
        property != nullptr ? property->qualifiedName : classInfo.qualifiedName;
    throw Ili2dbError(
        ErrorCode::UnsupportedFeature,
        subject + " uses " + feature + "; profile " + kSupportedProfile +
            " does not support it (" + planned + ")",
        std::move(context));
}

[[noreturn]] void unsupportedProfile(const std::string& message) {
    throw Ili2dbError(ErrorCode::UnsupportedMappingProfile, message);
}

// ---------------------------------------------------------------------------
// ModelIndexPass: collect flat classes and validate profile preconditions.
// Unsupported INTERLIS constructs fail closed with context, never silently.
// ---------------------------------------------------------------------------
struct ModelIndexPass final {
    static void run(PlannerState& state) {
        const MappingOptions& options = state.options;
        if (options.profile != kSupportedProfile) {
            unsupportedProfile("mapping profile '" + options.profile +
                               "' is not supported; expected '" +
                               kSupportedProfile + "'");
        }
        if (options.inheritance != InheritanceProfile::Smart2V1) {
            unsupportedProfile("only the Smart2V1 inheritance profile is "
                               "supported");
        }
        if (options.arcs != ArcStorage::PreserveCurves) {
            unsupportedProfile("arc stroking is not part of the MVP "
                               "profile; arcs are preserved losslessly");
        }
        if (options.arcTolerance.has_value()) {
            unsupportedProfile("arcTolerance requires the (unsupported) "
                               "stroke mode");
        }

        for (const ClassId& classId : state.view.transferableClasses()) {
            const ClassInfo classInfo = state.view.classInfo(classId);
            if (classInfo.model.value == kImplicitBaseModel) {
                continue;
            }
            if (classInfo.kind != ClassKind::Class) {
                unsupported(classInfo, nullptr,
                            classInfo.kind == ClassKind::Association
                                ? "an association class"
                                : "a transferable view",
                            "planned for a later phase");
            }
            if (classInfo.baseClass.has_value()) {
                unsupported(classInfo, nullptr,
                            "inheritance (EXTENDS)", "planned for phase 3");
            }
            for (const PropertyId& propertyId :
                 state.view.transferProperties(classId)) {
                const PropertyInfo property =
                    state.view.propertyInfo(propertyId);
                if (property.kind == PropertyKind::Role) {
                    unsupported(classInfo, &property,
                                "an association role",
                                "planned for phase 3");
                }
                if (const auto* scalar =
                        std::get_if<ScalarTypeInfo>(&property.type.value)) {
                    if (scalar->kind == ScalarKind::Unknown) {
                        unsupported(classInfo, &property,
                                    "a scalar type that is not supported "
                                    "(" + scalar->interlisTypeName + ")",
                                    "not supported by the profile");
                    }
                    continue;
                }
                if (const auto* collection =
                        std::get_if<model::CollectionTypeInfo>(
                            &property.type.value)) {
                    // The compiler wraps 0..1 structure attributes in a
                    // MultiValue; report them as structure attributes, not
                    // as collections.
                    if (collection->multiplicity.isSingleValued() &&
                        !collection->ordered &&
                        collection->elementType != nullptr &&
                        std::get_if<model::StructureTypeInfo>(
                            &collection->elementType->value) != nullptr) {
                        unsupported(classInfo, &property,
                                    "a structure attribute",
                                    "planned for phase 3");
                    }
                    unsupported(classInfo, &property,
                                "a BAG/LIST collection attribute",
                                "planned for phase 3");
                }
                if (std::get_if<model::StructureTypeInfo>(
                        &property.type.value) != nullptr) {
                    unsupported(classInfo, &property,
                                "a structure attribute",
                                "planned for phase 3");
                }
                if (std::get_if<model::ReferenceInfo>(
                        &property.type.value) != nullptr) {
                    unsupported(classInfo, &property,
                                "a reference attribute",
                                "planned for phase 3");
                }
                unsupported(classInfo, &property, "a geometry attribute",
                            "planned for phase 4");
            }
            state.flatClasses.push_back(classId);
        }
        // transferableClasses() is sorted by FQN; keep the invariant.
        std::sort(state.flatClasses.begin(), state.flatClasses.end());
    }
};

// ---------------------------------------------------------------------------
// ClassTablePlanningPass: one object table per flat class with the system
// columns T_Id, T_basket (option) and T_Ili_Tid (when the class has an OID).
// ---------------------------------------------------------------------------
struct ClassTablePlanningPass final {
    static void run(PlannerState& state) {
        for (const ClassId& classId : state.flatClasses) {
            const ClassInfo classInfo = state.view.classInfo(classId);

            TableMapping table;
            table.id = TableId(classInfo.qualifiedName);
            table.kind = TableKind::Object;
            table.mappedClass = classId;
            table.sqlName = state.registry.allocateTable(
                state.policy.tableNameCandidates(classInfo),
                classInfo.qualifiedName);

            auto appendColumn = [&](ColumnMapping column) {
                column.id = ColumnId(table.id.value + "." + column.sqlName);
                table.columns.push_back(std::move(column));
            };

            // T_Id — internal relational identity (03 §2/§3).
            {
                ColumnMapping column;
                column.sqlName = state.registry.allocateColumn(
                    table.id, kColumnInternalId, "system:" + table.id.value);
                column.logicalKind = LogicalColumnKind::Int64;
                column.source = SystemColumnSource{SystemColumnKind::InternalId};
                column.nullable = false;
                column.primaryKey = true;
                appendColumn(std::move(column));
            }

            // T_basket — dataset/basket basis (03 §3).
            if (state.options.persistBasket) {
                ColumnMapping column;
                column.sqlName = state.registry.allocateColumn(
                    table.id, kColumnBasket, "system:" + table.id.value);
                column.logicalKind = LogicalColumnKind::Int64;
                column.source = SystemColumnSource{SystemColumnKind::BasketId};
                column.nullable = false;
                appendColumn(std::move(column));
            }

            // T_Ili_Tid — INTERLIS transfer id / OID (03 §8). The column is
            // unbounded text (or native uuid on backends that support it),
            // matching the Java-compatible metadata contract.
            const model::OidInfo oid = state.view.oidInfo(classId);
            const bool hasTransferId = oid.domain.has_value();
            if (state.options.persistTransferIds && hasTransferId) {
                ColumnMapping column;
                column.sqlName = state.registry.allocateColumn(
                    table.id, kColumnIliTid, "system:" + table.id.value);
                const bool storeAsUuid =
                    oid.uuid && state.capabilities.supportsNativeUuid;
                column.logicalKind = storeAsUuid ? LogicalColumnKind::Uuid
                                                 : LogicalColumnKind::String;
                column.source = SystemColumnSource{SystemColumnKind::IliTid};
                column.nullable = true;
                appendColumn(std::move(column));
            }

            state.tables.push_back(std::move(table));

            ClassMapping classMapping;
            classMapping.classId = classId;
            classMapping.mainTable = TableId(classInfo.qualifiedName);
            classMapping.inheritance.classId = classId;
            classMapping.inheritance.strategy =
                ClassStorageStrategy::NewClass;
            classMapping.inheritance.tableChain.push_back(
                classMapping.mainTable);
            if (state.options.persistTransferIds && hasTransferId) {
                OidMapping oidMapping;
                oidMapping.column = ColumnId(classInfo.qualifiedName + "." +
                                             kColumnIliTid);
                oidMapping.domain = oid.domain;
                oidMapping.uuid = oid.uuid;
                classMapping.oid = std::move(oidMapping);
            }
            classMapping.topLevelTransferable = true;
            state.classMappings.push_back(std::move(classMapping));
        }
    }
};

// ---------------------------------------------------------------------------
// PropertyPlanningPass: flat scalar properties become columns of the class
// table plus one ScalarMapping each.
// ---------------------------------------------------------------------------
LogicalColumnKind logicalKindOf(const ScalarTypeInfo& scalar) {
    switch (scalar.kind) {
    case ScalarKind::Boolean:
        return LogicalColumnKind::Boolean;
    case ScalarKind::Integer: {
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
    case ScalarKind::Decimal:
        return LogicalColumnKind::Decimal;
    case ScalarKind::Double:
        return LogicalColumnKind::Double;
    case ScalarKind::Text:
    case ScalarKind::Enumeration:
    case ScalarKind::Uuid:
        return scalar.kind == ScalarKind::Uuid ? LogicalColumnKind::Uuid
                                               : LogicalColumnKind::String;
    case ScalarKind::Formatted:
        // Known INTERLIS date/time lexemes lower to logical date/time types;
        // other formatted types stay lexical text (03 §6.4).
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
    case ScalarKind::Xml:
        return LogicalColumnKind::Xml;
    case ScalarKind::Binary:
        return LogicalColumnKind::Binary;
    case ScalarKind::Unknown:
        break;
    }
    throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                      "unresolved scalar kind");
}

struct PropertyPlanningPass final {
    static void run(PlannerState& state) {
        for (std::size_t classIndex = 0;
             classIndex < state.flatClasses.size(); ++classIndex) {
            const ClassId& classId = state.flatClasses[classIndex];
            TableMapping& table = state.tables[classIndex];
            ClassMapping& classMapping = state.classMappings[classIndex];

            for (const PropertyId& propertyId :
                 state.view.transferProperties(classId)) {
                const PropertyInfo property =
                    state.view.propertyInfo(propertyId);
                const auto& scalar =
                    std::get<ScalarTypeInfo>(property.type.value);

                PropertyPath path;
                PropertyPathSegment segment;
                segment.kind = PathSegmentKind::Property;
                segment.property = propertyId;
                path.segments.push_back(std::move(segment));

                ColumnMapping column;
                column.sqlName = state.registry.allocateColumn(
                    table.id,
                    state.policy.preferredColumnName(path),
                    property.qualifiedName);
                column.id = ColumnId(table.id.value + "." + column.sqlName);
                column.logicalKind = logicalKindOf(scalar);
                column.source = PropertyColumnSource{path};
                column.nullable = property.multiplicity.min == 0;

                if (scalar.kind == ScalarKind::Text && scalar.maxLength) {
                    column.maxLength = scalar.maxLength;
                }
                if (scalar.kind == ScalarKind::Decimal) {
                    if (!scalar.precision.has_value() ||
                        !scalar.scale.has_value()) {
                        ErrorContext context;
                        context.classFqn = classMapping.classId.value;
                        context.propertyFqn = property.qualifiedName;
                        throw Ili2dbError(
                            ErrorCode::MappingInvariantViolation,
                            "decimal property without precision/scale",
                            std::move(context));
                    }
                    column.decimal =
                        DecimalSpec{*scalar.precision, *scalar.scale};
                }

                const ColumnId columnId = column.id;
                table.columns.push_back(std::move(column));

                ScalarMapping mapping;
                mapping.id = PropertyMappingId(property.qualifiedName);
                mapping.property = propertyId;
                mapping.path = std::move(path);
                mapping.table = table.id;
                mapping.column = columnId;
                mapping.scalarKind = scalar.kind;
                classMapping.properties.push_back(mapping.id);
                state.propertyMappings.push_back(std::move(mapping));
            }
        }
    }
};

// ---------------------------------------------------------------------------
// MetadataPlanningPass: persistable description of the mapping decisions.
// ---------------------------------------------------------------------------
struct MetadataPlanningPass final {
    static void run(PlannerState& state) {
        state.metadataPlan.profile = kSupportedProfile;
        const MappingOptions& options = state.options;
        std::vector<std::pair<std::string, std::string>> settings;
        settings.emplace_back("arcStorage", "PreserveCurves");
        settings.emplace_back("createForeignKeys",
                              options.createForeignKeys ? "true" : "false");
        settings.emplace_back("createForeignKeyIndexes",
                              options.createForeignKeyIndexes ? "true"
                                                              : "false");
        settings.emplace_back("inheritance", "Smart2V1");
        settings.emplace_back("persistBasket",
                              options.persistBasket ? "true" : "false");
        settings.emplace_back("persistDataset",
                              options.persistDataset ? "true" : "false");
        settings.emplace_back("persistTransferIds",
                              options.persistTransferIds ? "true" : "false");
        if (options.defaultCrs.has_value()) {
            settings.emplace_back(
                "defaultCrs",
                options.defaultCrs->authority + ":" +
                    std::to_string(options.defaultCrs->code));
        }
        std::sort(settings.begin(), settings.end());
        state.metadataPlan.settings = std::move(settings);
    }
};

// ---------------------------------------------------------------------------
// MappingValidationPass: invariant checks and freeze.
// ---------------------------------------------------------------------------
struct MappingValidationPass final {
    static RelationalModel run(PlannerState& state) {
        detail::RelationalModelBuilder builder(
            kSupportedProfile, state.capabilities);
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

        // Planner-level completeness checks that need the ModelView:
        // transient properties must never carry a mapping.
        for (const ClassMapping& classMapping : model.classes()) {
            const ClassInfo classInfo =
                state.view.classInfo(classMapping.classId);
            const auto declared =
                state.view.declaredProperties(classMapping.classId);
            const auto transferred =
                state.view.transferProperties(classMapping.classId);
            std::set<std::string> transferSet;
            for (const PropertyId& id : transferred) {
                transferSet.insert(id.value);
            }
            for (const PropertyId& id : declared) {
                if (transferSet.count(id.value) != 0) {
                    continue;
                }
                const PropertyInfo property = state.view.propertyInfo(id);
                if (!property.transient) {
                    continue;
                }
                for (const PropertyMapping& mapping : model.properties()) {
                    const PropertyId mapped =
                        std::visit(
                            [](const auto& entry) { return entry.property; },
                            mapping);
                    if (mapped == id) {
                        ErrorContext context;
                        context.classFqn = classInfo.qualifiedName;
                        context.propertyFqn = property.qualifiedName;
                        throw Ili2dbError(
                            ErrorCode::MappingInvariantViolation,
                            "transient property carries a mapping",
                            std::move(context));
                    }
                }
            }
        }
        return model;
    }
};

} // namespace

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
                       {}};
    ModelIndexPass::run(state);
    ClassTablePlanningPass::run(state);
    PropertyPlanningPass::run(state);
    MetadataPlanningPass::run(state);
    return MappingValidationPass::run(state);
}

} // namespace mapping
} // namespace ili2db
