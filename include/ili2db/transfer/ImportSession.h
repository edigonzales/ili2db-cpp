#pragma once

// ImportSession — state machine consuming iox reader events and writing
// rows (04 §3, 08 §G.51). Owns the transaction, dataset/basket context,
// IdentityMap, DeferredReferenceQueue (phase 6g) and StatementCache.
//
// The session is backend-neutral: SQL text comes from the injected
// SqlDialect, id allocation from the injected IdGenerator and
// dataset/basket persistence from the injected ImportMetadataWriter.

#include "ili2db/db/Connection.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/schema/SqlDialect.h"
#include "ili2db/transfer/DeferredReferenceQueue.h"
#include "ili2db/transfer/GeometryValueBinder.h"
#include "ili2db/transfer/IdentityMap.h"
#include "ili2db/transfer/ImportMetadataWriter.h"
#include "ili2db/transfer/ImportTypes.h"
#include "ili2db/transfer/StatementCache.h"

#include "iox/Events.h"

#include <chrono>
#include <memory>
#include <string>

namespace iox {
class Reader;
} // namespace iox

namespace ili2db {
namespace transfer {

class IdGenerator;

enum class ImportState {
    BeforeTransfer,
    InTransfer,
    InBasket,
    Finished,
    Failed
};

class ImportSession final {
public:
    ImportSession(db::Connection& connection,
                  const schema::SqlDialect& dialect,
                  const mapping::MappingCatalog& catalog,
                  IdGenerator& idGenerator,
                  GeometryValueBinder& geometryBinder,
                  ImportMetadataWriter& metadataWriter,
                  ImportOptions options);

    ImportSession(const ImportSession&) = delete;
    ImportSession& operator=(const ImportSession&) = delete;

    void startTransfer(const iox::StartTransferEvent& event);
    void startBasket(const iox::StartBasketEvent& event);
    void importObject(const iox::ObjectEvent& event);
    void endBasket(const iox::EndBasketEvent& event);
    ImportReport finishTransfer(const iox::EndTransferEvent& event);
    void rollback();

    /// Convenience: runs a pre-fed reader to completion. Streaming callers
    /// drive the event methods themselves via EventImporter.
    ImportReport run(iox::Reader& reader);

    ImportState state() const noexcept { return state_; }
    const ImportReport& report() const noexcept { return report_; }
    const ImportContext& context() const noexcept { return context_; }
    const IdentityMap& identities() const noexcept { return identities_; }

private:
    /// Resolves an XTF object tag to a catalog class (exact FQN first,
    /// then unique short-name match over the current topic).
    const mapping::ClassMapping& classByTag(std::string_view tag) const;

    void fail();

    db::Connection& connection_;
    const schema::SqlDialect& dialect_;
    const mapping::MappingCatalog& catalog_;
    IdGenerator& idGenerator_;
    GeometryValueBinder& geometryBinder_;
    ImportMetadataWriter& metadataWriter_;
    ImportOptions options_;

    ImportState state_ = ImportState::BeforeTransfer;
    ImportReport report_;
    ImportContext context_;
    IdentityMap identities_;
    DeferredReferenceQueue deferred_;
    StatementCache statements_;

    std::unique_ptr<db::Transaction> transaction_;
    std::string datasetName_;
    std::chrono::steady_clock::time_point startedAt_;
};

} // namespace transfer
} // namespace ili2db
