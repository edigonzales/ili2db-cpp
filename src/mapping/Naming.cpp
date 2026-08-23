#include "ili2db/mapping/Naming.h"

#include "ili2db/core/Error.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

namespace ili2db {
namespace mapping {

namespace {

std::string toLower(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    });
    return name;
}

} // namespace

#include "SqlKeywords.inc"

// ---------------------------------------------------------------------------
// NamingPolicy
// ---------------------------------------------------------------------------
NamingPolicy::NamingPolicy(NamingOptions options,
                           BackendCapabilities capabilities)
    : options_(std::move(options)),
      maxLength_(options_.maxIdentifierLength.has_value()
                     ? *options_.maxIdentifierLength
                     : capabilities.maxIdentifierLength) {}

std::string NamingPolicy::normalize(std::string name) const {
    if (options_.lowerCase) {
        name = toLower(std::move(name));
    }
    // Java-compatible reserved-word handling: SQL keywords (union of the
    // pinned ili2db baseline lists) get a leading "a", repeatedly.
    while (isSqlReservedWord(name)) {
        name = "a" + name;
    }
    return name;
}

std::string NamingPolicy::preferredTableName(
    const model::ClassInfo& classInfo) const {
    return normalize(classInfo.name);
}

std::string NamingPolicy::preferredSecondaryTableName(
    const model::ClassInfo& classInfo, const model::PropertyInfo& property,
    TableKind /*kind*/) const {
    return normalize(classInfo.name + "_" + property.name);
}

std::string NamingPolicy::preferredColumnName(const PropertyPath& path) const {
    std::string name;
    if (!path.segments.empty() &&
        path.segments.back().kind == PathSegmentKind::Property) {
        name = path.segments.back().property.value;
        const std::size_t dot = name.find_last_of('.');
        if (dot != std::string::npos) {
            name = name.substr(dot + 1);
        }
    }
    return normalize(name);
}

std::vector<std::string> NamingPolicy::tableNameCandidates(
    const model::ClassInfo& classInfo) const {
    std::vector<std::string> candidates;
    candidates.push_back(preferredTableName(classInfo));
    switch (options_.qualification) {
    case NameQualification::Optimized:
        if (classInfo.topic.has_value()) {
            const std::string topic = classInfo.topic->value;
            const std::size_t dot = topic.find_last_of('.');
            const std::string shortTopic =
                dot == std::string::npos ? topic : topic.substr(dot + 1);
            candidates.push_back(normalize(shortTopic + "_" +
                                           classInfo.name));
        }
        candidates.push_back(normalize(classInfo.qualifiedName));
        break;
    case NameQualification::TopicQualified:
        if (classInfo.topic.has_value()) {
            candidates.push_back(normalize(classInfo.topic->value));
            candidates.push_back(normalize(classInfo.qualifiedName));
        }
        break;
    case NameQualification::FullyQualified:
        candidates = {normalize(classInfo.qualifiedName)};
        break;
    }
    // Normalize candidates (drop dots from fully qualified fallbacks so the
    // result is a usable SQL identifier).
    for (std::string& candidate : candidates) {
        candidate = normalize(candidate);
        std::replace(candidate.begin(), candidate.end(), '.', '_');
    }
    return candidates;
}

// ---------------------------------------------------------------------------
// NameRegistry
// ---------------------------------------------------------------------------
NameRegistry::NameRegistry(NamingOptions options,
                           BackendCapabilities capabilities)
    : options_(std::move(options)),
      maxLength_(options_.maxIdentifierLength.has_value()
                     ? *options_.maxIdentifierLength
                     : capabilities.maxIdentifierLength) {}

std::string NameRegistry::fit(std::string name) const {
    if (name.size() <= maxLength_) {
        return name;
    }
    return name.substr(0, maxLength_);
}

std::string NameRegistry::fitWithSuffix(std::string base, int suffix) const {
    const std::string suffixText = "_" + std::to_string(suffix);
    const std::size_t baseLength =
        suffixText.size() >= maxLength_ ? 0 : maxLength_ - suffixText.size();
    return fit(std::move(base)).substr(0, baseLength) + suffixText;
}

bool NameRegistry::tableNameTaken(std::string_view name) const {
    std::string folded = options_.lowerCase ? toLower(std::string(name))
                                            : std::string(name);
    return tableNames_.count(folded) != 0;
}

bool NameRegistry::columnNameTaken(const TableId& table,
                                   std::string_view name) const {
    const auto entry = columnNames_.find(table.value);
    if (entry == columnNames_.end()) {
        return false;
    }
    const std::string folded =
        options_.lowerCase ? toLower(std::string(name)) : std::string(name);
    return entry->second.count(folded) != 0;
}

std::string NameRegistry::allocateTable(std::vector<std::string> candidates,
                                        std::string stableSourceKey) {
    for (std::string& candidate : candidates) {
        candidate = fit(std::move(candidate));
        if (candidate.empty()) {
            continue;
        }
        if (!tableNameTaken(candidate)) {
            tableNames_.insert(options_.lowerCase ? toLower(candidate)
                                                  : candidate);
            return candidate;
        }
    }
    std::string base = candidates.empty() ? "" : candidates.front();
    for (int suffix = 1; suffix <= 999; ++suffix) {
        const std::string candidate = fitWithSuffix(base, suffix);
        if (candidate.empty()) {
            continue;
        }
        if (!tableNameTaken(candidate)) {
            tableNames_.insert(options_.lowerCase ? toLower(candidate)
                                                  : candidate);
            return candidate;
        }
    }
    throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                      "unable to allocate a unique table name for '" +
                          stableSourceKey + "'");
}

std::string NameRegistry::allocateTable(std::string preferred,
                                        std::string stableSourceKey) {
    std::vector<std::string> candidates;
    candidates.push_back(std::move(preferred));
    return allocateTable(std::move(candidates), std::move(stableSourceKey));
}

std::string NameRegistry::allocateColumn(TableId table,
                                         std::string preferred,
                                         std::string stableSourceKey) {
    auto& taken = columnNames_[table.value];
    std::string candidate = fit(std::move(preferred));
    if (!candidate.empty() && !columnNameTaken(table, candidate)) {
        taken.insert(options_.lowerCase ? toLower(candidate) : candidate);
        return candidate;
    }
    for (int suffix = 1; suffix <= 999; ++suffix) {
        const std::string suffixed = fitWithSuffix(candidate, suffix);
        if (suffixed.empty()) {
            continue;
        }
        if (!columnNameTaken(table, suffixed)) {
            taken.insert(options_.lowerCase ? toLower(suffixed) : suffixed);
            return suffixed;
        }
    }
    throw Ili2dbError(ErrorCode::MappingInvariantViolation,
                      "unable to allocate a unique column name for '" +
                          stableSourceKey + "' in table '" + table.value +
                          "'");
}

bool NameRegistry::containsTable(std::string_view name) const {
    return tableNameTaken(name);
}

} // namespace mapping
} // namespace ili2db
