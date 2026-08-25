#include "ili2db/transfer/ImportSession.h"

#include "ili2db/core/Error.h"
#include "ili2db/transfer/GeometryBridge.h"
#include "ili2db/transfer/IdGenerator.h"
#include "ili2db/transfer/ObjectRowEncoder.h"
#include "ili2db/transfer/ValueCodec.h"

#include "iox/Reader.h"

#include <chrono>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace transfer {

namespace {

[[noreturn]] void transferError(const std::string& message) {
    throw Ili2dbError(ErrorCode::TransferError, message);
}

[[noreturn]] void unsupported(const std::string& what) {
    throw Ili2dbError(ErrorCode::UnsupportedFeature, what);
}

std::string defaultDatasetName() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const auto millis =
        std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
    return "import-" + std::to_string(millis);
}

/// Executes deferred reference updates through the StatementCache.
class SessionReferenceUpdater final : public ReferenceUpdater {
public:
    SessionReferenceUpdater(StatementCache& statements)
        : statements_(statements) {}

    void update(const DeferredReference& reference,
                const ObjectIdentity& target) override {
        std::vector<db::DbValue> params;
        params.emplace_back(target.sqlId);
        params.emplace_back(reference.sourceSqlId);
        statements_.deferredReferenceUpdate(reference.table,
                                            reference.column)
            .execute(params);
    }

private:
    StatementCache& statements_;
};

} // namespace

ImportSession::ImportSession(db::Connection& connection,
                             const schema::SqlDialect& dialect,
                             const mapping::MappingCatalog& catalog,
                             IdGenerator& idGenerator,
                             GeometryValueBinder& geometryBinder,
                             ImportMetadataWriter& metadataWriter,
                             ImportOptions options)
    : connection_(connection),
      dialect_(dialect),
      catalog_(catalog),
      idGenerator_(idGenerator),
      geometryBinder_(geometryBinder),
      metadataWriter_(metadataWriter),
      options_(std::move(options)),
      statements_(connection, dialect, catalog) {}

void ImportSession::fail() {
    state_ = ImportState::Failed;
    if (transaction_ != nullptr && !transaction_->finished()) {
        transaction_->rollback();
    }
}

void ImportSession::rollback() {
    fail();
}

void ImportSession::startTransfer(const iox::StartTransferEvent& event) {
    (void)event;
    if (state_ != ImportState::BeforeTransfer) {
        transferError("unexpected transfer start event");
    }
    startedAt_ = std::chrono::steady_clock::now();
    transaction_ = connection_.beginTransaction();

    datasetName_ = options_.datasetName.value_or(defaultDatasetName());
    const DatasetRow dataset = metadataWriter_.ensureDataset(
        connection_, idGenerator_.nextId(), datasetName_);
    context_.datasetSqlId = dataset.sqlId;

    state_ = ImportState::InTransfer;
}

void ImportSession::startBasket(const iox::StartBasketEvent& event) {
    if (state_ != ImportState::InTransfer) {
        transferError("unexpected basket start event");
    }
    const std::string topic = event.basket.topic.interlisName();
    std::string basketId = event.basket.basketId;
    if (basketId.empty()) {
        basketId = "b" + std::to_string(idGenerator_.nextId());
    }
    const BasketRow basket = metadataWriter_.createBasket(
        connection_, idGenerator_.nextId(),
        DatasetRow{context_.datasetSqlId, datasetName_}, basketId, topic,
        event.basket.domains);
    context_.basketSqlId = basket.sqlId;
    context_.basketId = basketId;
    context_.topic = topic;
    ++report_.baskets;
    state_ = ImportState::InBasket;
}

const mapping::ClassMapping& ImportSession::classByTag(
    std::string_view tag) const {
    // Exact FQN first.
    for (const mapping::ClassMapping& mapping : catalog_.relationalModel().classes()) {
        if (mapping.classId.value == tag) {
            return mapping;
        }
    }
    // Unique short-name match within the current topic.
    const mapping::ClassMapping* match = nullptr;
    for (const mapping::ClassMapping& mapping : catalog_.relationalModel().classes()) {
        const std::string& fqn = mapping.classId.value;
        const std::size_t dot = fqn.find_last_of('.');
        if (dot == std::string::npos || fqn.substr(dot + 1) != tag) {
            continue;
        }
        const std::string classTopic = fqn.substr(0, dot);
        if (!context_.topic.empty() && classTopic != context_.topic) {
            continue;
        }
        if (match != nullptr) {
            transferError("ambiguous class tag: " + std::string(tag));
        }
        match = &mapping;
    }
    if (match == nullptr) {
        transferError("unknown class tag: " + std::string(tag));
    }
    return *match;
}

void ImportSession::importObject(const iox::ObjectEvent& event) {
    if (state_ != ImportState::InBasket) {
        transferError("unexpected object event outside a basket");
    }
    const iox::IomObject& object = event.object;
    if (object.operation() != iox::ObjectOperation::Insert) {
        unsupported("XTF update/delete operations (not in the MVP import)");
    }

    const mapping::ClassMapping& classMapping =
        classByTag(object.tag().interlisName());

    ObjectIdentity identity;
    identity.sqlId = idGenerator_.nextId();
    if (options_.importTransferIds && object.oid().has_value()) {
        identity.iliTid = *object.oid();
    }
    identity.concreteClass = classMapping.classId;
    identity.basketSqlId = context_.basketSqlId;

    const ValueCodec codec(catalog_);
    GeometryBridge bridge;
    const ObjectRowEncoder encoder(catalog_, codec, bridge,
                                   geometryBinder_, idGenerator_,
                                   identities_, deferred_);
    const std::vector<RowMutation> mutations =
        encoder.encodeTopLevel(object, identity, context_);
    for (const RowMutation& mutation : mutations) {
        std::vector<db::DbValue> values;
        values.reserve(mutation.values.size());
        for (const BoundColumnValue& bound : mutation.values) {
            values.push_back(bound.second);
        }
        statements_.insert(mutation.table).execute(values);
        switch (catalog_.table(mutation.table).kind) {
        case mapping::TableKind::Structure:
            ++report_.structureRows;
            break;
        case mapping::TableKind::PrimitiveCollection:
            ++report_.collectionRows;
            break;
        case mapping::TableKind::Association:
            ++report_.associationRows;
            break;
        case mapping::TableKind::Object:
        case mapping::TableKind::SecondaryGeometry:
        case mapping::TableKind::Metadata:
            break;
        }
    }

    if (identity.iliTid.has_value()) {
        identities_.add(IdentityKey{context_.basketId, *identity.iliTid},
                        identity);
    }
    ++report_.objects;

    // Patch every reference whose target arrived with this object.
    SessionReferenceUpdater updater(statements_);
    report_.deferredReferences +=
        deferred_.resolveAvailable(identities_, updater);
}

void ImportSession::endBasket(const iox::EndBasketEvent& event) {
    (void)event;
    if (state_ != ImportState::InBasket) {
        transferError("unexpected basket end event");
    }
    context_.basketSqlId = 0;
    context_.basketId.clear();
    context_.topic.clear();
    state_ = ImportState::InTransfer;
}

ImportReport ImportSession::finishTransfer(
    const iox::EndTransferEvent& event) {
    (void)event;
    if (state_ != ImportState::InTransfer) {
        transferError("unexpected transfer end event");
    }
    // Every deferred reference must resolve before commit (04 §13.2).
    SessionReferenceUpdater updater(statements_);
    deferred_.resolveAllOrThrow(identities_, updater);
    statements_.flush();
    transaction_->commit();
    state_ = ImportState::Finished;
    report_.duration = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - startedAt_);
    return report_;
}

ImportReport ImportSession::run(iox::Reader& reader) {
    while (true) {
        const iox::ReadOutcome outcome = reader.next();
        switch (outcome.progress) {
        case iox::ReaderProgress::Event: {
            const iox::IoxEvent& event = *outcome.event;
            std::visit(
                [&](const auto& concrete) {
                    using T = std::decay_t<decltype(concrete)>;
                    if constexpr (std::is_same_v<T,
                                                 iox::StartTransferEvent>) {
                        startTransfer(concrete);
                    } else if constexpr (std::is_same_v<
                                             T, iox::StartBasketEvent>) {
                        startBasket(concrete);
                    } else if constexpr (std::is_same_v<T,
                                                        iox::ObjectEvent>) {
                        importObject(concrete);
                    } else if constexpr (std::is_same_v<
                                             T, iox::EndBasketEvent>) {
                        endBasket(concrete);
                    } else if constexpr (std::is_same_v<
                                             T, iox::EndTransferEvent>) {
                        finishTransfer(concrete);
                    }
                },
                event);
            break;
        }
        case iox::ReaderProgress::NeedInput:
            // The reader was pre-fed; signal end of input once.
            reader.finish();
            break;
        case iox::ReaderProgress::End:
            return report_;
        }
    }
}

} // namespace transfer
} // namespace ili2db
