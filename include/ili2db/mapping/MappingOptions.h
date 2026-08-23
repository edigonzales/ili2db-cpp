#pragma once

// Mapping options for the ili2db-smart2-v1 profile
// (08-class-and-api-specification.md §C.11/§C.12).
//
// No flags exist for not-yet-supported Java transformations: unsupported
// configuration fails closed with UnsupportedMappingProfile instead.

#include "ili2db/model/Ids.h"

#include <cstddef>
#include <optional>
#include <string>

namespace ili2db {
namespace mapping {

enum class InheritanceProfile {
    Smart2V1
};

/// Circle arcs are preserved losslessly by default; Stroke is a later
/// explicit compatibility mode (03-object-relational-mapping.md §13.2).
enum class ArcStorage {
    PreserveCurves,
    Stroke  // not implemented in the MVP profile
};

enum class NameQualification {
    Optimized,
    TopicQualified,
    FullyQualified
};

struct NamingOptions final {
    NameQualification qualification = NameQualification::Optimized;
    std::optional<std::size_t> maxIdentifierLength;
    bool lowerCase = true;
};

struct CrsBinding final {
    std::string authority = "EPSG";
    int code = 0;
    std::optional<model::DomainId> genericDomain;
};

struct MappingOptions final {
    std::string profile = "ili2db-smart2-v1";
    InheritanceProfile inheritance = InheritanceProfile::Smart2V1;
    ArcStorage arcs = ArcStorage::PreserveCurves;
    std::optional<double> arcTolerance;  // only meaningful for Stroke
    bool createForeignKeys = true;
    bool createForeignKeyIndexes = true;
    bool persistBasket = true;
    bool persistDataset = true;
    bool persistTransferIds = true;
    std::optional<CrsBinding> defaultCrs;
    NamingOptions naming;
};

} // namespace mapping
} // namespace ili2db
