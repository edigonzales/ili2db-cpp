#include "ili2db/transfer/StatementCache.h"

#include "ili2db/core/Error.h"

#include <string>
#include <utility>

namespace ili2db {
namespace transfer {

namespace {

[[noreturn]] void unsupported(const std::string& what) {
    throw Ili2dbError(ErrorCode::UnsupportedFeature, what);
}

} // namespace

StatementCache::StatementCache(db::Connection& connection,
                               const schema::SqlDialect& dialect,
                               const mapping::MappingCatalog& catalog)
    : connection_(connection), dialect_(dialect), catalog_(catalog) {}

std::string StatementCache::nextStatementName(const char* prefix) {
    return std::string(prefix) + std::to_string(statementCounter_++);
}

db::PreparedStatement& StatementCache::insert(mapping::TableId table) {
    auto entry = inserts_.find(table.value);
    if (entry != inserts_.end()) {
        return *entry->second;
    }
    const mapping::TableMapping& mapping = catalog_.table(table);
    const std::string name = nextStatementName("ili2db_ins_");
    auto statement =
        connection_.prepare(name, dialect_.renderInsert(mapping));
    db::PreparedStatement& reference = *statement;
    inserts_.emplace(table.value, std::move(statement));
    return reference;
}

db::PreparedStatement& StatementCache::deferredReferenceUpdate(
    mapping::PropertyMappingId referenceMapping) {
    auto entry = updates_.find(referenceMapping.value);
    if (entry != updates_.end()) {
        return *entry->second;
    }
    const auto* reference = std::get_if<mapping::ReferenceMapping>(
        &catalog_.relationalModel().propertyMapping(referenceMapping));
    if (reference == nullptr) {
        throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                          "deferred reference update for non-reference "
                          "mapping");
    }
    const std::string name = nextStatementName("ili2db_upd_");
    auto statement = connection_.prepare(
        name, dialect_.renderDeferredReferenceUpdate(*reference));
    db::PreparedStatement& result = *statement;
    updates_.emplace(referenceMapping.value, std::move(statement));
    return result;
}

void StatementCache::flush() {}

} // namespace transfer
} // namespace ili2db
