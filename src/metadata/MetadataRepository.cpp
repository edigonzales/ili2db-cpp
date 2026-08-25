#include "ili2db/metadata/MetadataRepository.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/Table.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ili2db {
namespace metadata {

namespace {

using db::DbValue;

constexpr const char* kSettingPrefix = "ch.interlis.ili2db.cpp.";

[[noreturn]] void metadataError(const std::string& message) {
    throw Ili2dbError(ErrorCode::MetadataMissing, message);
}

std::string expectText(const db::RowCursor& cursor, std::size_t column) {
    if (cursor.isNull(column)) {
        return {};
    }
    const db::DbValue value = cursor.value(column);
    const auto* text = std::get_if<std::string>(&value);
    if (text == nullptr) {
        metadataError("metadata row: unexpected non-text column");
    }
    return *text;
}

/// Java-compatible table kind tag (ch.ehi.ili2db.tableKind values); only
/// written for kinds where Java persists the same marker.
std::optional<std::string> javaTableKindTag(mapping::TableKind kind) {
    switch (kind) {
    case mapping::TableKind::Association:
        return std::string("ASSOCIATION");
    case mapping::TableKind::Structure:
        return std::string("STRUCTURE");
    case mapping::TableKind::Object:
    case mapping::TableKind::PrimitiveCollection:
    case mapping::TableKind::SecondaryGeometry:
    case mapping::TableKind::Metadata:
        return std::nullopt;
    }
    return std::nullopt;
}

} // namespace

MetadataRepository::MetadataRepository(MetadataDialect dialect,
                                       std::string schema)
    : dialect_(dialect), schema_(std::move(schema)) {}

std::string MetadataRepository::quote(std::string_view identifier) const {
    if (dialect_ == MetadataDialect::PostgreSql) {
        std::string result = "\"";
        for (const char character : identifier) {
            result += character;
            if (character == '"') {
                result += '"';
            }
        }
        result += '"';
        return result;
    }
    // GeoPackage/SQLite: identifiers were created unquoted in lower case;
    // plain references keep the catalog access simple.
    return std::string(identifier);
}

std::string MetadataRepository::qualified(std::string_view table) const {
    if (dialect_ == MetadataDialect::PostgreSql && !schema_.empty()) {
        return quote(schema_) + "." + quote(table);
    }
    return quote(table);
}

void MetadataRepository::writeMapping(
    db::Connection& connection, const mapping::MappingCatalog& catalog,
    const std::vector<StoredModelSource>& models) const {
    const mapping::MetadataPlan& plan = catalog.metadataPlan();

    // T_ILI2DB_SETTINGS: profile and planning decisions under the
    // ch.interlis.ili2db.cpp namespace plus the profile tag.
    {
        std::vector<std::pair<std::string, std::string>> settings;
        settings.emplace_back("profile", catalog.profile());
        for (const auto& setting : plan.settings) {
            settings.emplace_back(setting.first, setting.second);
        }
        std::sort(settings.begin(), settings.end());
        auto statement = connection.prepare(
            "md_settings_insert",
            "INSERT INTO " + qualified("t_ili2db_settings") +
                " (tag, setting) VALUES ($1, $2)");
        for (const auto& setting : settings) {
            statement->execute({DbValue{kSettingPrefix + setting.first},
                                DbValue{setting.second}});
        }
    }

    // T_ILI2DB_CLASSNAME.
    {
        auto statement = connection.prepare(
            "md_classname_insert",
            "INSERT INTO " + qualified("t_ili2db_classname") +
                " (iliname, sqlname) VALUES ($1, $2)");
        for (const auto& entry : plan.classNames) {
            statement->execute(
                {DbValue{entry.iliName}, DbValue{entry.sqlName}});
        }
    }

    // T_ILI2DB_ATTRNAME.
    {
        auto statement = connection.prepare(
            "md_attrname_insert",
            "INSERT INTO " + qualified("t_ili2db_attrname") +
                " (iliname, sqlname, colowner) VALUES ($1, $2, $3)");
        for (const auto& entry : plan.attributeNames) {
            statement->execute({DbValue{entry.iliName},
                                DbValue{entry.sqlName},
                                DbValue{entry.ownerSqlTable}});
        }
    }

    // T_ILI2DB_INHERITANCE: one row per direct superclass edge.
    {
        auto statement = connection.prepare(
            "md_inheritance_insert",
            "INSERT INTO " + qualified("t_ili2db_inheritance") +
                " (thisclass, baseclass) VALUES ($1, $2)");
        for (const auto& entry : plan.inheritance) {
            if (!entry.baseClass.has_value()) {
                continue;
            }
            statement->execute({DbValue{entry.classIliName},
                                DbValue{*entry.baseClass}});
        }
    }

    // T_ILI2DB_TABLE_PROP: table kind for non-object tables.
    {
        auto statement = connection.prepare(
            "md_table_prop_insert",
            "INSERT INTO " + qualified("t_ili2db_table_prop") +
                " (tablename, tag, setting) VALUES ($1, $2, $3)");
        for (const mapping::TableMapping& table :
             catalog.relationalModel().tables()) {
            const auto tag = javaTableKindTag(table.kind);
            if (!tag.has_value()) {
                continue;
            }
            statement->execute({DbValue{table.sqlName},
                                DbValue{"ch.ehi.ili2db.tableKind"},
                                DbValue{*tag}});
        }
    }

    // T_ILI2DB_MODEL: model name, INTERLIS version and content so that
    // export does not depend on external model paths
    // (05-database-backends.md §8).
    {
        auto statement = connection.prepare(
            "md_model_insert",
            "INSERT INTO " + qualified("t_ili2db_model") +
                " (filename, iliversion, modelname, content) "
                "VALUES ($1, $2, $3, $4)");
        for (const StoredModelSource& model : models) {
            statement->execute(
                {DbValue{model.uri}, DbValue{model.iliVersion},
                 DbValue{model.modelName}, DbValue{model.content}});
        }
    }
}

std::vector<SettingRecord> MetadataRepository::readSettings(
    db::Connection& connection) const {
    std::vector<SettingRecord> records;
    auto cursor = connection.query(
        "SELECT tag, setting FROM " + qualified("t_ili2db_settings") +
            " ORDER BY tag",
        {});
    while (cursor->next()) {
        SettingRecord record;
        record.key = expectText(*cursor, 0);
        record.value = expectText(*cursor, 1);
        records.push_back(std::move(record));
    }
    return records;
}

std::vector<ClassNameRecord> MetadataRepository::readClassNames(
    db::Connection& connection) const {
    std::vector<ClassNameRecord> records;
    auto cursor = connection.query(
        "SELECT iliname, sqlname FROM " + qualified("t_ili2db_classname") +
            " ORDER BY iliname",
        {});
    while (cursor->next()) {
        ClassNameRecord record;
        record.iliName = expectText(*cursor, 0);
        record.sqlName = expectText(*cursor, 1);
        records.push_back(std::move(record));
    }
    return records;
}

std::vector<AttributeNameRecord> MetadataRepository::readAttributeNames(
    db::Connection& connection) const {
    std::vector<AttributeNameRecord> records;
    auto cursor = connection.query(
        "SELECT iliname, colowner, sqlname FROM " +
            qualified("t_ili2db_attrname") +
            " ORDER BY iliname, colowner, sqlname",
        {});
    while (cursor->next()) {
        AttributeNameRecord record;
        record.iliName = expectText(*cursor, 0);
        record.ownerSqlTable = expectText(*cursor, 1);
        record.sqlName = expectText(*cursor, 2);
        records.push_back(std::move(record));
    }
    return records;
}

std::vector<InheritanceRecord> MetadataRepository::readInheritance(
    db::Connection& connection) const {
    std::vector<InheritanceRecord> records;
    auto cursor = connection.query(
        "SELECT thisclass, baseclass FROM " +
            qualified("t_ili2db_inheritance") +
            " ORDER BY thisclass, baseclass",
        {});
    while (cursor->next()) {
        InheritanceRecord record;
        record.thisClass = expectText(*cursor, 0);
        record.superClass = expectText(*cursor, 1);
        records.push_back(std::move(record));
    }
    return records;
}

std::vector<TablePropertyRecord> MetadataRepository::readTableProperties(
    db::Connection& connection) const {
    std::vector<TablePropertyRecord> records;
    auto cursor = connection.query(
        "SELECT tablename, tag, setting FROM " +
            qualified("t_ili2db_table_prop") +
            " ORDER BY tablename, tag",
        {});
    while (cursor->next()) {
        TablePropertyRecord record;
        record.tableName = expectText(*cursor, 0);
        record.tag = expectText(*cursor, 1);
        record.value = expectText(*cursor, 2);
        records.push_back(std::move(record));
    }
    return records;
}

std::vector<StoredModelSource> MetadataRepository::readModels(
    db::Connection& connection) const {
    std::vector<StoredModelSource> records;
    auto cursor = connection.query(
        "SELECT filename, iliversion, modelname, content FROM " +
            qualified("t_ili2db_model") + " ORDER BY filename",
        {});
    while (cursor->next()) {
        StoredModelSource record;
        record.uri = expectText(*cursor, 0);
        record.iliVersion = expectText(*cursor, 1);
        record.modelName = expectText(*cursor, 2);
        record.content = expectText(*cursor, 3);
        records.push_back(std::move(record));
    }
    return records;
}

void MetadataRepository::verifyMapping(
    db::Connection& connection,
    const mapping::MappingCatalog& catalog) const {
    const mapping::MetadataPlan& plan = catalog.metadataPlan();

    // Settings: the profile must match when our writer recorded it; Java
    // schemas do not store the cpp profile tag, so the class/attribute/
    // inheritance records below are the compatibility check there.
    {
        std::map<std::string, std::string> settings;
        for (const SettingRecord& record : readSettings(connection)) {
            settings[record.key] = record.value;
        }
        const std::string profileKey =
            std::string(kSettingPrefix) + "profile";
        if (settings.count(profileKey) != 0 &&
            settings[profileKey] != catalog.profile()) {
            throw Ili2dbError(
                ErrorCode::MetadataMismatch,
                "stored profile does not match the planned mapping: '" +
                    settings[profileKey] + "' vs '" + catalog.profile() +
                    "'");
        }
    }

    // Class names: every planned entry must be stored identically; extra
    // rows from other tools (e.g. abstract classes) are tolerated.
    {
        std::set<std::string> expected;
        for (const auto& entry : plan.classNames) {
            expected.insert(entry.iliName + "=" + entry.sqlName);
        }
        std::set<std::string> actual;
        for (const ClassNameRecord& record : readClassNames(connection)) {
            actual.insert(record.iliName + "=" + record.sqlName);
        }
        std::vector<std::string> missing;
        for (const std::string& entry : expected) {
            if (actual.count(entry) == 0) {
                missing.push_back(entry);
            }
        }
        if (!missing.empty()) {
            throw Ili2dbError(
                ErrorCode::MetadataMismatch,
                "stored class names are missing mapping entries: " +
                    missing.front());
        }
    }

    // Attribute names: subset semantics, as above.
    {
        std::set<std::string> expected;
        for (const auto& entry : plan.attributeNames) {
            expected.insert(entry.iliName + "|" + entry.ownerSqlTable + "|" +
                            entry.sqlName);
        }
        std::set<std::string> actual;
        for (const AttributeNameRecord& record :
             readAttributeNames(connection)) {
            actual.insert(record.iliName + "|" + record.ownerSqlTable +
                          "|" + record.sqlName);
        }
        std::vector<std::string> missing;
        for (const std::string& entry : expected) {
            if (actual.count(entry) == 0) {
                missing.push_back(entry);
            }
        }
        if (!missing.empty()) {
            throw Ili2dbError(
                ErrorCode::MetadataMismatch,
                "stored attribute names are missing mapping entries: " +
                    missing.front());
        }
    }

    // Inheritance edges: subset semantics, as above.
    {
        std::set<std::string> expected;
        for (const auto& entry : plan.inheritance) {
            if (entry.baseClass.has_value()) {
                expected.insert(entry.classIliName + "<" +
                                *entry.baseClass);
            }
        }
        std::set<std::string> actual;
        for (const InheritanceRecord& record :
             readInheritance(connection)) {
            actual.insert(record.thisClass + "<" + record.superClass);
        }
        std::vector<std::string> missing;
        for (const std::string& entry : expected) {
            if (actual.count(entry) == 0) {
                missing.push_back(entry);
            }
        }
        if (!missing.empty()) {
            throw Ili2dbError(
                ErrorCode::MetadataMismatch,
                "stored inheritance is missing mapping entries: " +
                    missing.front());
        }
    }
}

std::vector<DatasetRecord> MetadataRepository::readDatasets(
    db::Connection& connection) const {
    std::vector<DatasetRecord> records;
    auto cursor = connection.query(
        "SELECT t_id, datasetname FROM " +
            qualified("t_ili2db_dataset") + " ORDER BY t_id",
        {});
    while (cursor->next()) {
        DatasetRecord record;
        const db::DbValue idValue = cursor->value(0);
        if (const auto* id = std::get_if<std::int64_t>(&idValue)) {
            record.sqlId = *id;
        } else if (const auto* id =
                       std::get_if<std::int32_t>(&idValue)) {
            record.sqlId = *id;
        }
        record.name = expectText(*cursor, 1);
        records.push_back(std::move(record));
    }
    return records;
}

std::vector<BasketRecord> MetadataRepository::readBaskets(
    db::Connection& connection, std::int64_t datasetSqlId) const {
    std::vector<BasketRecord> records;
    auto cursor = connection.query(
        "SELECT t_id, t_ili_tid, topic FROM " +
            qualified("t_ili2db_basket") +
            " WHERE dataset = $1 ORDER BY t_id",
        {db::DbValue{datasetSqlId}});
    while (cursor->next()) {
        BasketRecord record;
        const db::DbValue idValue = cursor->value(0);
        if (const auto* id = std::get_if<std::int64_t>(&idValue)) {
            record.sqlId = *id;
        } else if (const auto* id =
                       std::get_if<std::int32_t>(&idValue)) {
            record.sqlId = *id;
        }
        record.basketId = expectText(*cursor, 1);
        record.topic = expectText(*cursor, 2);
        record.datasetSqlId = datasetSqlId;
        // Java does not always persist the BID; synthesize a stable one
        // from the basket's SQL id so exports stay deterministic.
        if (record.basketId.empty()) {
            record.basketId = "b" + std::to_string(record.sqlId);
        }
        records.push_back(std::move(record));
    }
    return records;
}

DatasetRecord MetadataRepository::ensureDataset(
    db::Connection& connection, std::int64_t sqlId,
    std::string_view name) const {
    auto cursor = connection.query(
        "SELECT t_id FROM " + qualified("t_ili2db_dataset") +
            " WHERE datasetname = $1",
        {DbValue{std::string(name)}});
    if (cursor->next() && !cursor->isNull(0)) {
        const db::DbValue value = cursor->value(0);
        const auto* existing = std::get_if<std::int64_t>(&value);
        if (existing == nullptr) {
            metadataError("t_ili2db_dataset.t_id is not an integer");
        }
        DatasetRecord record;
        record.sqlId = *existing;
        record.name = std::string(name);
        return record;
    }

    auto statement = connection.prepare(
        "md_dataset_insert",
        "INSERT INTO " + qualified("t_ili2db_dataset") +
            " (t_id, datasetname) VALUES ($1, $2)");
    statement->execute(
        {DbValue{sqlId}, DbValue{std::string(name)}});
    DatasetRecord record;
    record.sqlId = sqlId;
    record.name = std::string(name);
    return record;
}

BasketRecord MetadataRepository::createBasket(
    db::Connection& connection, std::int64_t sqlId,
    const DatasetRecord& dataset, std::string_view basketId,
    std::string_view topic,
    const std::vector<std::string>& domains) const {
    std::string domainText;
    for (const std::string& domain : domains) {
        if (!domainText.empty()) {
            domainText += ",";
        }
        domainText += domain;
    }
    auto statement = connection.prepare(
        "md_basket_insert",
        "INSERT INTO " + qualified("t_ili2db_basket") +
            " (t_id, dataset, topic, t_ili_tid, attachmentkey, domains) "
            "VALUES ($1, $2, $3, $4, $5, $6)");
    statement->execute(
        {DbValue{sqlId}, DbValue{dataset.sqlId},
         DbValue{std::string(topic)}, DbValue{std::string(basketId)},
         DbValue{std::string("")},
         domainText.empty() ? db::DbValue{db::Null{}}
                            : db::DbValue{domainText}});
    BasketRecord record;
    record.sqlId = sqlId;
    record.basketId = std::string(basketId);
    record.topic = std::string(topic);
    record.datasetSqlId = dataset.sqlId;
    return record;
}

} // namespace metadata
} // namespace ili2db
