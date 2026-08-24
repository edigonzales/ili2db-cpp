#pragma once

// MetadataRepository — T_ILI2DB_* writer/reader
// (05-database-backends.md §7–§12, 08-class-and-api-specification.md §F).
//
// Phase 5 scope: writeMapping plus the record readers needed to verify the
// persisted mapping directly after create-schema. The MappingCatalog
// reconstruction against an existing database (readMapping) and the
// dataset/basket writer follow in phases 6/7.
//
// Deviation note (08 §F.40): writeMapping accepts
// std::vector<StoredModelSource> instead of ilic::ModelSourceBundle so the
// metadata module does not depend on ilic types
// (02-architecture.md §3.1: metadata -> core, mapping, schema, db).

#include "ili2db/db/Connection.h"
#include "ili2db/mapping/MappingCatalog.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ili2db {
namespace metadata {

enum class MetadataDialect {
    PostgreSql,
    GeoPackage
};

struct ModelRecord final {
    std::string modelName;
    std::string iliVersion;
    std::optional<std::string> fileContent;
};

struct ClassNameRecord final {
    std::string iliName;
    std::string sqlName;
};

struct AttributeNameRecord final {
    std::string iliName;
    std::string ownerSqlTable;
    std::string sqlName;
};

struct SettingRecord final {
    std::string key;
    std::string value;
};

struct InheritanceRecord final {
    std::string thisClass;
    std::string superClass;
};

struct TablePropertyRecord final {
    std::string tableName;
    std::string tag;
    std::string value;
};

struct StoredModelSource final {
    std::string uri;
    std::string modelName;
    std::string iliVersion;
    std::string content;
};

struct DatasetRecord final {
    std::int64_t sqlId = 0;
    std::string name;
};

struct BasketRecord final {
    std::int64_t sqlId = 0;
    std::string basketId;
    std::string topic;
    std::int64_t datasetSqlId = 0;
};

class MetadataRepository final {
public:
    /// `schema` is the database schema hosting the T_ILI2DB_* tables
    /// (PostgreSQL); ignored by GeoPackage.
    MetadataRepository(MetadataDialect dialect, std::string schema);

    /// Writes the mapping metadata of a freshly planned schema into the
    /// T_ILI2DB_* tables (which must already exist).
    void writeMapping(db::Connection& connection,
                      const mapping::MappingCatalog& catalog,
                      const std::vector<StoredModelSource>& models) const;

    std::vector<SettingRecord> readSettings(
        db::Connection& connection) const;
    std::vector<ClassNameRecord> readClassNames(
        db::Connection& connection) const;
    std::vector<AttributeNameRecord> readAttributeNames(
        db::Connection& connection) const;
    std::vector<InheritanceRecord> readInheritance(
        db::Connection& connection) const;
    std::vector<TablePropertyRecord> readTableProperties(
        db::Connection& connection) const;
    std::vector<StoredModelSource> readModels(
        db::Connection& connection) const;

    /// Verifies the persisted mapping metadata against a freshly planned
    /// catalog (02 §4.3: DB metadata + model -> catalog; the catalog is
    /// re-planned from the stored model content and the DB must match).
    /// Throws MetadataMismatch with a precise diff on divergence.
    void verifyMapping(db::Connection& connection,
                       const mapping::MappingCatalog& catalog) const;

    /// All datasets, ordered by t_id.
    std::vector<DatasetRecord> readDatasets(
        db::Connection& connection) const;

    /// All baskets of one dataset, ordered by t_id (deterministic export
    /// order, 04 §20).
    std::vector<BasketRecord> readBaskets(
        db::Connection& connection, std::int64_t datasetSqlId) const;

    /// Finds or creates the dataset row (04 §5.1); reuses an existing
    /// dataset with the same name so repeated imports stay deterministic.
    DatasetRecord ensureDataset(db::Connection& connection,
                                std::int64_t sqlId,
                                std::string_view name) const;

    /// Inserts one basket row (04 §5.2). Plain values instead of
    /// iox::StartBasketEvent keep the metadata module free of iox types
    /// (02-architecture.md §3.1); the session extracts the fields.
    BasketRecord createBasket(db::Connection& connection,
                              std::int64_t sqlId,
                              const DatasetRecord& dataset,
                              std::string_view basketId,
                              std::string_view topic,
                              const std::vector<std::string>& domains) const;

private:
    /// Schema-qualified, dialect-quoted table reference.
    std::string qualified(std::string_view table) const;
    std::string quote(std::string_view identifier) const;

    MetadataDialect dialect_;
    std::string schema_;
};

} // namespace metadata
} // namespace ili2db
