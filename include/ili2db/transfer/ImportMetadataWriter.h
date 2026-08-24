#pragma once

// ImportMetadataWriter — dataset/basket persistence injected by the
// backend (04 §5). The interface keeps the transfer layer free of the
// metadata module (02-architecture.md §3.1); the postgres backend adapts
// MetadataRepository behind it.

#include "ili2db/db/Connection.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ili2db {
namespace transfer {

struct DatasetRow final {
    std::int64_t sqlId = 0;
    std::string name;
};

struct BasketRow final {
    std::int64_t sqlId = 0;
    std::string basketId;
    std::string topic;
    std::int64_t datasetSqlId = 0;
};

class ImportMetadataWriter {
public:
    virtual ~ImportMetadataWriter() = default;

    /// Finds or creates the dataset row; `sqlId` is the id to use when a
    /// new row must be inserted.
    virtual DatasetRow ensureDataset(db::Connection& connection,
                                     std::int64_t sqlId,
                                     std::string_view name) = 0;

    virtual BasketRow createBasket(
        db::Connection& connection, std::int64_t sqlId,
        const DatasetRow& dataset, std::string_view basketId,
        std::string_view topic,
        const std::vector<std::string>& domains) = 0;
};

} // namespace transfer
} // namespace ili2db
