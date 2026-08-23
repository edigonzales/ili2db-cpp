#include "ili2db/mapping/RelationalModel.h"

#include "ili2db/core/Error.h"

#include <cstdio>
#include <cstdint>
#include <string>
#include <utility>

namespace ili2db {
namespace mapping {

// Defined in MappingJson.cpp (internal linkage surface).
std::string toCanonicalJson(const RelationalModel& model);

namespace {

// FNV-1a 64-bit over the canonical JSON bytes: stable across platforms,
// sufficient as an identity fingerprint for mapping snapshots (not security
// relevant).
std::string fnv1a64(const std::string& input) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char c : input) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx",
                  static_cast<unsigned long long>(hash));
    return std::string(buffer);
}

} // namespace

const std::string& RelationalModel::profile() const noexcept {
    return profile_;
}

const BackendCapabilities& RelationalModel::capabilities() const noexcept {
    return capabilities_;
}

const std::vector<TableMapping>& RelationalModel::tables() const noexcept {
    return tables_;
}

const std::vector<ClassMapping>& RelationalModel::classes() const noexcept {
    return classes_;
}

const std::vector<PropertyMapping>& RelationalModel::properties()
    const noexcept {
    return properties_;
}

const TableMapping& RelationalModel::table(TableId tableId) const {
    for (const TableMapping& candidate : tables_) {
        if (candidate.id == tableId) {
            return candidate;
        }
    }
    ErrorContext context;
    context.table = tableId.value;
    throw Ili2dbError(ErrorCode::InvalidArgument,
                      "unknown table id '" + tableId.value + "'",
                      std::move(context));
}

const ClassMapping& RelationalModel::classMapping(
    model::ClassId classId) const {
    for (const ClassMapping& candidate : classes_) {
        if (candidate.classId == classId) {
            return candidate;
        }
    }
    ErrorContext context;
    context.classFqn = classId.value;
    throw Ili2dbError(ErrorCode::InvalidArgument,
                      "unknown class id '" + classId.value + "'",
                      std::move(context));
}

const PropertyMapping& RelationalModel::propertyMapping(
    PropertyMappingId id) const {
    for (const PropertyMapping& candidate : properties_) {
        const PropertyMappingId candidateId =
            std::visit([](const auto& mapping) { return mapping.id; },
                       candidate);
        if (candidateId == id) {
            return candidate;
        }
    }
    ErrorContext context;
    context.propertyFqn = id.value;
    throw Ili2dbError(ErrorCode::InvalidArgument,
                      "unknown property mapping id '" + id.value + "'",
                      std::move(context));
}

const MetadataPlan& RelationalModel::metadataPlan() const noexcept {
    return metadataPlan_;
}

std::string RelationalModel::canonicalJson() const {
    return toCanonicalJson(*this);
}

std::string RelationalModel::fingerprint() const {
    return fnv1a64(canonicalJson());
}

} // namespace mapping
} // namespace ili2db
