#include "ili2db/transfer/ObjectAssembler.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/Column.h"

#include "iox/IomName.h"

#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace transfer {

namespace {

using mapping::ColumnMapping;
using mapping::SystemColumnKind;
using mapping::TableMapping;

[[noreturn]] void exportError(const std::string& message) {
    throw Ili2dbError(ErrorCode::TransferError, message);
}

std::string shortName(std::string_view fqn) {
    const std::size_t dot = fqn.find_last_of('.');
    return dot == std::string_view::npos ? std::string(fqn)
                                         : std::string(fqn.substr(dot + 1));
}

iox::IomObject makeReferenceObject(const TransferIdentity& identity,
                                   const std::string& basketId) {
    iox::IomObject reference(iox::IomName("REF"));
    iox::ReferenceInfo info;
    info.targetOid = identity.iliTid;
    // Cross-basket references carry an explicit BID (XTF semantics).
    if (identity.basketId.has_value() &&
        *identity.basketId != basketId) {
        info.targetBasketId = *identity.basketId;
    }
    reference.setReference(std::move(info));
    return reference;
}

/// Attribute name for transfer-side embedded associations: the short
/// association name (Java-compatible); in XTF 2.4 the name carries the
/// model namespace ("http://www.interlis.ch/xtf/2.4/<Model>").
iox::IomName embeddedAttributeName(iox::XtfVersion version,
                                   std::string_view associationFqn,
                                   std::string_view local) {
    if (version == iox::XtfVersion::V24) {
        const std::size_t dot = associationFqn.find('.');
        const std::string modelName =
            dot == std::string_view::npos
                ? std::string(associationFqn)
                : std::string(associationFqn.substr(0, dot));
        return iox::IomName(
            std::string(local),
            iox::XmlQualifiedName(
                "http://www.interlis.ch/xtf/2.4/" + modelName,
                std::string(local)));
    }
    return iox::IomName(std::string(local));
}

} // namespace

ObjectAssembler::ObjectAssembler(const mapping::MappingCatalog& catalog,
                                 const ValueCodec& codec,
                                 GeometryBridge& geometryBridge,
                                 ExportLookup& lookup,
                                 std::string currentBasketId,
                                 iox::XtfVersion xtfVersion)
    : catalog_(catalog),
      codec_(codec),
      geometryBridge_(geometryBridge),
      lookup_(lookup),
      basketId_(std::move(currentBasketId)),
      xtfVersion_(xtfVersion) {}

const db::DbValue& ObjectAssembler::valueOf(const ExportRow& row,
                                            mapping::TableId table,
                                            mapping::ColumnId column) const {
    (void)table;
    for (const auto& entry : row.values) {
        if (entry.first == column) {
            return entry.second;
        }
    }
    std::string available;
    for (const auto& entry : row.values) {
        available += entry.first.value + ";";
    }
    exportError("export row is missing column " + column.value +
                " (have: " + available + ")");
}

iox::IomObject ObjectAssembler::assemble(
    const ExportRow& row, const mapping::ClassMapping& classMapping) const {
    iox::IomObject object(iox::IomName(classMapping.classId.value));

    // Class-membership sets for the property visitor below.
    std::set<std::string> chainTables;
    std::set<std::string> chainClasses;
    for (const mapping::TableId& tableId :
         classMapping.inheritance.tableChain) {
        chainTables.insert(tableId.value);
        const mapping::TableMapping& table = catalog_.table(tableId);
        if (table.mappedClass.has_value()) {
            chainClasses.insert(table.mappedClass->value);
        }
    }

    // TID/OID from the t_ili_tid column of the first chain table.
    const TableMapping& firstTable =
        catalog_.table(classMapping.inheritance.tableChain.front());
    const auto iliTid = firstTable.systemColumn(SystemColumnKind::IliTid);
    if (iliTid.has_value()) {
        const db::DbValue& value =
            valueOf(row, firstTable.id, *iliTid);
        if (const auto* text = std::get_if<std::string>(&value)) {
            object.setOid(*text);
        } else if (const auto* uuid = std::get_if<db::Uuid>(&value)) {
            object.setOid(uuid->text);
        }
    }

    for (const mapping::PropertyMapping& property :
         catalog_.relationalModel().properties()) {
        std::visit(
            [&](const auto& alternative) {
                using T = std::decay_t<decltype(alternative)>;
                if constexpr (std::is_same_v<T, mapping::ScalarMapping>) {
                    if (chainTables.count(alternative.table.value) == 0) {
                        return;  // not a property of this class chain
                    }
                    if (!std::holds_alternative<
                            mapping::PropertyColumnSource>(
                            catalog_.table(alternative.table)
                                .column(alternative.column)
                                .source)) {
                        return;  // system columns are not properties
                    }
                    const db::DbValue& value =
                        valueOf(row, alternative.table,
                                alternative.column);
                    if (std::holds_alternative<db::Null>(value)) {
                        return;
                    }
                    object.setPrimitive(
                        iox::IomName(
                            shortName(alternative.property.value)),
                        codec_.encodePrimitive(value, alternative));
                } else if constexpr (std::is_same_v<
                                         T, mapping::ReferenceMapping>) {
                    if (chainTables.count(alternative.sourceTable.value) ==
                        0) {
                        return;
                    }
                    const std::string& fqn =
                        alternative.property.value;
                    const std::size_t dot = fqn.find_last_of('.');
                    const std::string owner =
                        dot == std::string::npos
                            ? std::string()
                            : fqn.substr(0, dot);
                    // Embedded lightweight roles use the association FQN
                    // as attribute name (reader/writer contract).
                    const std::string attribute =
                        owner.empty() ||
                                owner == classMapping.classId.value
                            ? shortName(fqn)
                            : shortName(owner);
                    const bool embedded =
                        !owner.empty() &&
                        owner != classMapping.classId.value;
                    const db::DbValue& value =
                        valueOf(row, alternative.sourceTable,
                                alternative.valueColumn);
                    if (std::holds_alternative<db::Null>(value)) {
                        return;
                    }
                    const auto* sqlId = std::get_if<std::int64_t>(&value);
                    if (sqlId == nullptr) {
                        return;  // external/lexical reference value
                    }
                    const TransferIdentity identity =
                        lookup_.targetIdentity(*sqlId, alternative);
                    object.setObject(
                        embedded ? embeddedAttributeName(
                                       xtfVersion_, owner, attribute)
                                 : iox::IomName(attribute),
                        makeReferenceObject(identity, basketId_));
                } else if constexpr (std::is_same_v<
                                         T, mapping::StructureMapping>) {
                    if (chainTables.count(
                            alternative.parent.parentTable.value) == 0) {
                        return;
                    }
                    assembleStructures(object, row, alternative);
                } else if constexpr (std::is_same_v<
                                         T, mapping::CollectionMapping>) {
                    const std::string owner =
                        alternative.property.value.substr(
                            0, alternative.property.value.find_last_of('.'));
                    if (chainClasses.count(owner) == 0) {
                        return;
                    }
                    assembleCollections(object, row, alternative);
                } else if constexpr (std::is_same_v<
                                         T, mapping::GeometryMapping>) {
                    if (chainTables.count(alternative.table.value) == 0) {
                        return;
                    }
                    const db::DbValue& value =
                        valueOf(row, alternative.table,
                                alternative.column);
                    if (const auto* bytes =
                            std::get_if<ili2db::Bytes>(&value)) {
                        const db::GeometryDbValue geometry{*bytes,
                                                           alternative.crs.code};
                        object.setObject(
                            iox::IomName(
                                shortName(alternative.property.value)),
                            geometryBridge_.toIomGeometry(geometry,
                                                          alternative));
                    }
                }
            },
            property);
    }

    assembleEmbeddedAssociations(object, row.sqlId, classMapping.classId);
    return object;
}

void ObjectAssembler::assembleStructures(
    iox::IomObject& object, const ExportRow& row,
    const mapping::StructureMapping& structure) const {
    const std::string name = shortName(structure.property.value);
    const TableMapping& table = catalog_.table(structure.table);
    const std::vector<ExportRow> rows =
        lookup_.structureRows(row.sqlId, structure);
    for (const ExportRow& structureRow : rows) {
        iox::IomObject instance(
            iox::IomName(structure.structureClass.value));
        for (const mapping::PropertyMapping& property :
             catalog_.relationalModel().properties()) {
            std::visit(
                [&](const auto& alternative) {
                    using T = std::decay_t<decltype(alternative)>;
                    if constexpr (std::is_same_v<
                                      T, mapping::ScalarMapping>) {
                        if (alternative.table != structure.table) {
                            return;
                        }
                        const db::DbValue& value =
                            valueOf(structureRow, alternative.table,
                                    alternative.column);
                        if (std::holds_alternative<db::Null>(value)) {
                            return;
                        }
                        instance.setPrimitive(
                            iox::IomName(
                                shortName(alternative.property.value)),
                            codec_.encodePrimitive(value, alternative));
                    } else if constexpr (std::is_same_v<
                                             T,
                                             mapping::StructureMapping>) {
                        if (alternative.parent.parentTable !=
                            structure.table) {
                            return;
                        }
                        assembleStructures(instance, structureRow,
                                           alternative);
                    } else if constexpr (std::is_same_v<
                                             T,
                                             mapping::CollectionMapping>) {
                        const std::string ownerFqn =
                            alternative.property.value.substr(
                                0,
                                alternative.property.value.find_last_of('.'));
                        if (ownerFqn != structure.structureClass.value) {
                            return;
                        }
                        assembleCollections(instance, structureRow,
                                            alternative);
                    }
                },
                property);
        }
        object.appendObject(iox::IomName(name), std::move(instance));
    }
}

void ObjectAssembler::assembleCollections(
    iox::IomObject& object, const ExportRow& row,
    const mapping::CollectionMapping& collection) const {
    const std::string name = shortName(collection.property.value);
    const TableMapping& table = catalog_.table(collection.table);
    const ColumnMapping& valueColumn = table.column(collection.valueColumn);
    const std::vector<ExportRow> rows =
        lookup_.collectionRows(row.sqlId, collection);
    for (const ExportRow& collectionRow : rows) {
        const db::DbValue& value =
            valueOf(collectionRow, collection.table,
                    collection.valueColumn);
        if (collection.referenceValues &&
            valueColumn.logicalKind == mapping::LogicalColumnKind::Int64) {
            const auto* sqlId = std::get_if<std::int64_t>(&value);
            if (sqlId == nullptr) {
                object.appendPrimitive(iox::IomName(name), "");
                continue;
            }
            // Synthesize a ReferenceMapping for the lookup: the planner
            // stores single-target reference collections as SQL ids.
            mapping::ReferenceMapping synthetic;
            synthetic.sourceTable = collection.table;
            synthetic.valueColumn = collection.valueColumn;
            const TableMapping& collectionTable =
                catalog_.table(collection.table);
            for (const mapping::ForeignKeyMapping& fk :
                 collectionTable.foreignKeys) {
                if (!fk.sourceColumns.empty() &&
                    fk.sourceColumns.front() == collection.valueColumn) {
                    mapping::ReferenceTarget target;
                    target.table = fk.targetTable;
                    for (const mapping::ClassMapping& candidate :
                         catalog_.relationalModel().classes()) {
                        if (candidate.mainTable == fk.targetTable) {
                            target.classId = candidate.classId;
                        }
                    }
                    synthetic.targets.push_back(std::move(target));
                    break;
                }
            }
            if (synthetic.targets.empty()) {
                exportError("reference collection without target table");
            }
            const TransferIdentity identity =
                lookup_.targetIdentity(*sqlId, synthetic);
            object.appendObject(iox::IomName(name),
                                makeReferenceObject(identity, basketId_));
        } else {
            if (std::holds_alternative<db::Null>(value)) {
                object.appendPrimitive(iox::IomName(name), "");
                continue;
            }
            // Lexical values (text, references stored as TID text,
            // numbers) pass through the codec.
            mapping::ScalarMapping synthetic;
            synthetic.table = collection.table;
            synthetic.column = collection.valueColumn;
            synthetic.path = mapping::PropertyPath{};
            object.appendPrimitive(
                iox::IomName(name),
                codec_.encodePrimitive(value, synthetic));
        }
    }
}

void ObjectAssembler::assembleEmbeddedAssociations(
    iox::IomObject& object, std::int64_t containerSqlId,
    const model::ClassId& containerClass) const {
    for (const mapping::ClassMapping& candidate :
         catalog_.relationalModel().classes()) {
        if (candidate.mainTable.value.empty()) {
            continue;
        }
        const TableMapping& table = catalog_.table(candidate.mainTable);
        if (table.kind != mapping::TableKind::Association ||
            !candidate.embeddedRole.has_value()) {
            continue;
        }
        // The payload is embedded in the class of the OPPOSITE role; the
        // embedded role's column carries the REF target.
        const mapping::ReferenceMapping* embeddedReference = nullptr;
        const mapping::ReferenceMapping* carrierReference = nullptr;
        for (const mapping::PropertyMapping& property :
             catalog_.relationalModel().properties()) {
            const auto* reference =
                std::get_if<mapping::ReferenceMapping>(&property);
            if (reference == nullptr ||
                reference->sourceTable != candidate.mainTable) {
                continue;
            }
            if (reference->property == *candidate.embeddedRole) {
                embeddedReference = reference;
            } else {
                carrierReference = reference;
            }
        }
        if (embeddedReference == nullptr || carrierReference == nullptr) {
            continue;
        }
        bool isCarrierClass = false;
        for (const mapping::ReferenceTarget& target :
             carrierReference->targets) {
            if (target.classId == containerClass) {
                isCarrierClass = true;
            }
        }
        if (!isCarrierClass) {
            continue;
        }

        const std::string& associationFqn = candidate.classId.value;
        const std::string attribute = shortName(associationFqn);
        const std::vector<ExportRow> rows = lookup_.embeddedAssociationRows(
            containerSqlId, candidate, carrierReference->valueColumn);
        for (const ExportRow& associationRow : rows) {
            // Payload: REF to the embedded role's target plus the
            // association attributes.
            const iox::IomName payloadTag{associationFqn};
            iox::IomObject payload(payloadTag);
            bool hasReference = false;
            for (const mapping::PropertyMapping& property :
                 catalog_.relationalModel().properties()) {
                std::visit(
                    [&](const auto& alternative) {
                        using T = std::decay_t<decltype(alternative)>;
                        if constexpr (std::is_same_v<
                                          T, mapping::ScalarMapping>) {
                            if (alternative.table != candidate.mainTable) {
                                return;
                            }
                            const db::DbValue& value =
                                valueOf(associationRow, alternative.table,
                                        alternative.column);
                            if (std::holds_alternative<db::Null>(value)) {
                                return;
                            }
                            payload.setPrimitive(
                                iox::IomName(shortName(
                                    alternative.property.value)),
                                codec_.encodePrimitive(value, alternative));
                        } else if constexpr (std::is_same_v<
                                                 T,
                                                 mapping::ReferenceMapping>) {
                            if (alternative.sourceTable !=
                                    candidate.mainTable ||
                                alternative.property !=
                                    *candidate.embeddedRole) {
                                return;
                            }
                            const db::DbValue& value =
                                valueOf(associationRow,
                                        alternative.sourceTable,
                                        alternative.valueColumn);
                            const auto* sqlId =
                                std::get_if<std::int64_t>(&value);
                            if (sqlId == nullptr) {
                                return;
                            }
                            const TransferIdentity identity =
                                lookup_.targetIdentity(*sqlId, alternative);
                            iox::ReferenceInfo info;
                            info.targetOid = identity.iliTid;
                            if (identity.basketId.has_value() &&
                                *identity.basketId != basketId_) {
                                info.targetBasketId = *identity.basketId;
                            }
                            payload.setReference(std::move(info));
                            hasReference = true;
                        }
                    },
                    property);
            }
            if (hasReference) {
                object.appendObject(
                    embeddedAttributeName(xtfVersion_, associationFqn,
                                          attribute),
                    std::move(payload));
            }
        }
    }
}

} // namespace transfer
} // namespace ili2db
