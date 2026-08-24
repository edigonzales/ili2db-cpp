#include "ili2db/transfer/ExportSession.h"

#include "ili2db/core/Error.h"
#include "ili2db/transfer/ClassReadPlanBuilder.h"
#include "ili2db/transfer/ExportLookup.h"
#include "ili2db/transfer/ExportTypes.h"
#include "ili2db/transfer/GeometryBridge.h"
#include "ili2db/transfer/ObjectAssembler.h"
#include "ili2db/transfer/ValueCodec.h"

#include "iox/IomName.h"

#include <chrono>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace transfer {

namespace {

[[noreturn]] void exportError(const std::string& message) {
    throw Ili2dbError(ErrorCode::TransferError, message);
}

ExportRow readRow(const schema::SqlDialect& dialect,
                  const mapping::TableMapping& table,
                  db::RowCursor& cursor) {
    ExportRow row;
    std::size_t position = 0;
    const db::DbValue idValue = cursor.value(position);
    if (const auto* id = std::get_if<std::int64_t>(&idValue)) {
        row.sqlId = *id;
    } else if (const auto* id = std::get_if<std::int32_t>(&idValue)) {
        row.sqlId = *id;
    }
    ++position;
    for (const mapping::ColumnMapping& column : table.columns) {
        if (column.source.index() == 0) {
            const auto& system =
                std::get<mapping::SystemColumnSource>(column.source);
            if (system.kind == mapping::SystemColumnKind::BasketId ||
                system.kind == mapping::SystemColumnKind::InternalId) {
                continue;
            }
        }
        db::DbValue value = cursor.isNull(position)
                                ? db::DbValue{db::Null{}}
                                : cursor.value(position);
        row.values.emplace_back(column.id, std::move(value));
        ++position;
    }
    (void)dialect;
    return row;
}

} // namespace

ExportSession::ExportSession(db::Connection& connection,
                             const schema::SqlDialect& dialect,
                             const mapping::MappingCatalog& catalog,
                             ExportOptions options, DatasetRow dataset,
                             std::vector<BasketRow> baskets)
    : connection_(connection),
      dialect_(dialect),
      catalog_(catalog),
      options_(std::move(options)),
      dataset_(std::move(dataset)),
      baskets_(std::move(baskets)) {}

void ExportSession::exportBasket(iox::Writer& writer,
                                 const BasketRow& basket) {
    const ClassReadPlanBuilder planBuilder;
    ExportLookup lookup(connection_, catalog_, dialect_);
    const ValueCodec codec(catalog_);
    GeometryBridge bridge;
    const ObjectAssembler assembler(catalog_, codec, bridge, lookup,
                                    basket.basketId, options_.xtfVersion);

    iox::StartBasketEvent startBasket;
    startBasket.basket.topic = iox::IomName(basket.topic);
    startBasket.basket.basketId = basket.basketId;
    writer.write(startBasket);

    // Topological class order: a class is exported after the classes its
    // references target, so NOT NULL reference columns (e.g. embedded
    // association roles) never meet a forward reference. Deterministic:
    // FQN order as the stable tie-break (04 §20).
    struct ClassEntry final {
        const mapping::ClassMapping* mapping = nullptr;
        std::vector<std::string> dependencies;
    };
    std::vector<ClassEntry> entries;
    for (const mapping::ClassMapping& classMapping :
         catalog_.relationalModel().classes()) {
        if (classMapping.mainTable.value.empty()) {
            continue;
        }
        const mapping::TableMapping& table =
            catalog_.table(classMapping.mainTable);
        if (table.kind == mapping::TableKind::Association &&
            classMapping.embeddedRole.has_value()) {
            continue;  // exported embedded in their container
        }
        ClassEntry entry;
        entry.mapping = &classMapping;
        for (const mapping::TableId& chainTable :
             classMapping.inheritance.tableChain) {
            for (const mapping::PropertyMapping& property :
                 catalog_.relationalModel().properties()) {
                const auto* reference =
                    std::get_if<mapping::ReferenceMapping>(&property);
                if (reference == nullptr ||
                    reference->sourceTable != chainTable) {
                    continue;
                }
                for (const mapping::ReferenceTarget& target :
                     reference->targets) {
                    if (target.classId != classMapping.classId) {
                        entry.dependencies.push_back(
                            target.classId.value);
                    }
                }
            }
        }
        entries.push_back(std::move(entry));
    }
    std::vector<const mapping::ClassMapping*> ordered;
    std::set<std::string> placed;
    while (ordered.size() < entries.size()) {
        bool progress = false;
        for (const ClassEntry& entry : entries) {
            if (placed.count(entry.mapping->classId.value) != 0) {
                continue;
            }
            bool ready = true;
            for (const std::string& dependency : entry.dependencies) {
                if (placed.count(dependency) == 0) {
                    ready = false;
                    break;
                }
            }
            if (ready) {
                ordered.push_back(entry.mapping);
                placed.insert(entry.mapping->classId.value);
                progress = true;
            }
        }
        if (!progress) {
            // Cyclic references: append the remainder in FQN order.
            for (const ClassEntry& entry : entries) {
                if (placed.count(entry.mapping->classId.value) == 0) {
                    ordered.push_back(entry.mapping);
                }
            }
            break;
        }
    }

    for (const mapping::ClassMapping* classMapping : ordered) {
        const mapping::TableMapping& table =
            catalog_.table(classMapping->mainTable);
        const ClassReadPlan plan =
            planBuilder.build(*classMapping, catalog_, dialect_);
        auto cursor =
            connection_.query(plan.sql, {db::DbValue{basket.sqlId}});
        while (cursor->next()) {
            const ExportRow row =
                readRow(dialect_, table, *cursor);
            iox::ObjectEvent event;
            event.object = assembler.assemble(row, *classMapping);
            writer.write(event);
            ++report_.objects;
        }
    }

    iox::EndBasketEvent endBasket;
    writer.write(endBasket);
    ++report_.baskets;
}

ExportReport ExportSession::run(
    iox::Writer& writer, const std::vector<iox::ModelEntry>& models) {
    const auto started = std::chrono::steady_clock::now();

    iox::StartTransferEvent startTransfer;
    startTransfer.header.version = options_.xtfVersion;
    startTransfer.header.models = models;
    writer.write(startTransfer);

    for (const BasketRow& basket : baskets_) {
        exportBasket(writer, basket);
    }

    iox::EndTransferEvent endTransfer;
    writer.write(endTransfer);
    writer.flush();
    writer.close();

    report_.duration = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    return report_;
}

} // namespace transfer
} // namespace ili2db
