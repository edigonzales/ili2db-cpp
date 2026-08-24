#pragma once

// PgImportMetadataWriter — adapts the T_ILI2DB_DATASET/BASKET tables of
// the metadata repository to the transfer-layer interface.

#include "ili2db/transfer/ImportMetadataWriter.h"

#include "ili2db/metadata/MetadataRepository.h"

#include <string>

namespace ili2db {
namespace postgres {

class PgImportMetadataWriter final : public transfer::ImportMetadataWriter {
public:
    explicit PgImportMetadataWriter(std::string schema)
        : repository_(metadata::MetadataDialect::PostgreSql,
                      std::move(schema)) {}

    transfer::DatasetRow ensureDataset(db::Connection& connection,
                                       std::int64_t sqlId,
                                       std::string_view name) override {
        const metadata::DatasetRecord record =
            repository_.ensureDataset(connection, sqlId, name);
        return transfer::DatasetRow{record.sqlId, record.name};
    }

    transfer::BasketRow createBasket(
        db::Connection& connection, std::int64_t sqlId,
        const transfer::DatasetRow& dataset, std::string_view basketId,
        std::string_view topic,
        const std::vector<std::string>& domains) override {
        const metadata::DatasetRecord datasetRecord{dataset.sqlId,
                                                    dataset.name};
        const metadata::BasketRecord record = repository_.createBasket(
            connection, sqlId, datasetRecord, basketId, topic, domains);
        return transfer::BasketRow{record.sqlId, record.basketId,
                                   record.topic, record.datasetSqlId};
    }

private:
    metadata::MetadataRepository repository_;
};

} // namespace postgres
} // namespace ili2db
