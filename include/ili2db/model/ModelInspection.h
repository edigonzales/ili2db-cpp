#pragma once

// ModelInspection — read-only DTO for `inspect-model` and its canonical JSON
// representation (08-class-and-api-specification.md §J.66, phase 1 golden
// output contract).
//
// The canonical JSON is a test/CLI contract, not a binary ABI. It contains
// no pointers, no addresses and no build paths; object order is
// deterministic (sorted by stable IDs; properties in normative transfer
// order).

#include "ili2db/model/Types.h"

#include <optional>
#include <string>
#include <vector>

namespace ili2db {
namespace model {

class ModelView;

struct ModelInspection final {
    struct PropertyEntry final {
        std::string id;
        std::string name;
        PropertyKind kind = PropertyKind::Attribute;
        bool transient = false;
        bool mandatory = false;
        Multiplicity multiplicity;
        ResolvedType type;
    };

    struct ClassEntry final {
        std::string id;
        std::string name;
        std::string qualifiedName;
        ClassKind kind = ClassKind::Class;
        bool abstract = false;
        bool final = false;
        bool generic = false;
        std::optional<std::string> baseClass;
        std::vector<std::string> directSubclasses;
        std::optional<std::string> oidDomain;
        bool oidUuid = false;
        bool noOid = false;
        std::vector<PropertyEntry> properties;
    };

    struct TopicEntry final {
        std::string name;
        std::string qualifiedName;
        std::vector<ClassEntry> classes;
    };

    struct ModelEntry final {
        std::string name;
        std::string iliVersion;
        std::vector<TopicEntry> topics;
        std::vector<ClassEntry> classes;  // classes outside any topic
    };

    std::vector<ModelEntry> models;

    /// Builds the inspection from a ModelView. The implicit INTERLIS base
    /// model is excluded (it is a compiler artifact, not a user model).
    static ModelInspection build(const ModelView& view);
};

/// Canonical JSON serialization of a ModelInspection. Deterministic for
/// equal model content; used for the phase 1 golden files.
std::string toCanonicalJson(const ModelInspection& inspection);

} // namespace model
} // namespace ili2db
