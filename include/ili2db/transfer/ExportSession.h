#pragma once

// ExportSession — streams database rows back to XTF events
// (04 §18, 08 §G.55). Backend-neutral: SQL text comes from the injected
// dialect; the dataset/basket selection is prepared by the caller (the
// metadata repository stays outside the transfer layer, 02 §3.1).

#include "ili2db/db/Connection.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/schema/SqlDialect.h"
#include "ili2db/transfer/ImportMetadataWriter.h"
#include "ili2db/transfer/ImportTypes.h"

#include "iox/Events.h"
#include "iox/Writer.h"

#include <string>
#include <vector>

namespace ili2db {
namespace transfer {

class ExportSession final {
public:
    ExportSession(db::Connection& connection,
                  const schema::SqlDialect& dialect,
                  const mapping::MappingCatalog& catalog,
                  ExportOptions options, DatasetRow dataset,
                  std::vector<BasketRow> baskets);

    /// Streams the selected dataset to the writer. The writer is expected
    /// to be model-aware (IlicXtfWriter); the session itself is not.
    ExportReport run(iox::Writer& writer,
                     const std::vector<iox::ModelEntry>& models);

    const ExportReport& report() const noexcept { return report_; }

private:
    void exportBasket(iox::Writer& writer, const BasketRow& basket);

    db::Connection& connection_;
    const schema::SqlDialect& dialect_;
    const mapping::MappingCatalog& catalog_;
    ExportOptions options_;
    DatasetRow dataset_;
    std::vector<BasketRow> baskets_;
    ExportReport report_;
};

} // namespace transfer
} // namespace ili2db
