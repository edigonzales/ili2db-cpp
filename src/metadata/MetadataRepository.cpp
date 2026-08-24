#include "ili2db/metadata/MetadataRepository.h"

#include "ili2db/core/Error.h"
#include "ili2db/db/DbValue.h"
#include "ili2db/mapping/Table.h"

#include <algorithm>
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
                " (tag, settingvalue) VALUES ($1, $2)");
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
                " (iliname, sqlname, owner) VALUES ($1, $2, $3)");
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
                " (thisclass, superclass) VALUES ($1, $2)");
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
                " (tablename, tag, value) VALUES ($1, $2, $3)");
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
                " (file, iliversion, modelname, content) "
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
        "SELECT tag, settingvalue FROM " + qualified("t_ili2db_settings") +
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
        "SELECT iliname, owner, sqlname FROM " +
            qualified("t_ili2db_attrname") +
            " ORDER BY iliname, owner, sqlname",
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
        "SELECT thisclass, superclass FROM " +
            qualified("t_ili2db_inheritance") +
            " ORDER BY thisclass, superclass",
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
        "SELECT tablename, tag, value FROM " +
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
        "SELECT file, iliversion, modelname, content FROM " +
            qualified("t_ili2db_model") + " ORDER BY file",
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

} // namespace metadata
} // namespace ili2db
