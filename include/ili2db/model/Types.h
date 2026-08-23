#pragma once

// Value types of the model adapter layer
// (08-class-and-api-specification.md §B.5–B.9).
//
// All types are plain value objects: no owning pointers into the metamodel,
// no build paths, no addresses. `ResolvedType` uses a shared_ptr only as the
// immutable type-tree backbone for recursive collection element types
// (explicitly sanctioned by the specification).

#include "ili2db/model/Ids.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace ili2db {
namespace model {

// ---------------------------------------------------------------------------
// Multiplicity
// ---------------------------------------------------------------------------
struct Multiplicity final {
    std::uint64_t min = 0;
    std::optional<std::uint64_t> max;

    bool isSingleValued() const noexcept {
        return max.has_value() && *max == 1;
    }
    bool isOptional() const noexcept { return min == 0; }
    bool isUnbounded() const noexcept { return !max.has_value(); }
};

// ---------------------------------------------------------------------------
// Class kinds
// ---------------------------------------------------------------------------
enum class ClassKind {
    Class,
    Structure,
    Association,
    View
};

enum class RoleStrongness {
    Association,
    Aggregation,
    Composition
};

// ---------------------------------------------------------------------------
// Scalar and geometry kinds
// ---------------------------------------------------------------------------
enum class ScalarKind {
    Boolean,
    Integer,
    Decimal,
    Double,
    Text,
    Formatted,
    Enumeration,
    Uuid,
    Xml,
    Binary,
    Unknown
};

enum class GeometryKind {
    Coord,
    MultiCoord,
    Polyline,
    DirectedPolyline,
    MultiPolyline,
    Surface,
    Area,
    MultiSurface,
    MultiArea
};

// ---------------------------------------------------------------------------
// Resolved type model
// ---------------------------------------------------------------------------
struct ScalarTypeInfo final {
    ScalarKind kind = ScalarKind::Unknown;
    std::optional<std::uint32_t> maxLength;
    std::optional<std::int64_t> minInteger;
    std::optional<std::int64_t> maxInteger;
    std::optional<std::uint32_t> precision;
    std::optional<std::uint32_t> scale;
    std::optional<DomainId> domain;
    std::string interlisTypeName;
};

struct GeometryInfo final {
    GeometryKind kind = GeometryKind::Coord;
    int dimension = 2;
    std::optional<DomainId> coordinateDomain;
    std::optional<double> maxOverlap;
    bool hasArcs = false;
    bool hasCustomLineForms = false;
    bool hasLineAttributes = false;
};

struct ReferenceInfo final {
    bool external = false;
    bool embedded = false;
    bool ordered = false;
    RoleStrongness strongness = RoleStrongness::Association;
    std::vector<ClassId> targetClasses;
};

struct StructureTypeInfo final {
    ClassId structureClass;
};

struct CrsInfo final {
    std::string authority;
    int code = 0;
    std::optional<DomainId> coordinateDomain;
};

struct GenericBindingSet final {
    std::map<DomainId, DomainId> domainBindings;
};

struct ResolvedType;

struct CollectionTypeInfo final {
    bool ordered = false;
    Multiplicity multiplicity;
    std::shared_ptr<const ResolvedType> elementType;
};

struct ResolvedType final {
    std::variant<ScalarTypeInfo, GeometryInfo, ReferenceInfo,
                 StructureTypeInfo, CollectionTypeInfo>
        value;
};

// ---------------------------------------------------------------------------
// OID information (06-implementation-phases.md phase 1)
// ---------------------------------------------------------------------------
struct OidInfo final {
    std::optional<DomainId> domain;
    bool uuid = false;
};

// ---------------------------------------------------------------------------
// Property kinds and info
// ---------------------------------------------------------------------------
enum class PropertyKind {
    Attribute,
    Role
};

struct PropertyInfo final {
    PropertyId id;
    ClassId owner;
    std::string name;
    std::string qualifiedName;
    PropertyKind kind = PropertyKind::Attribute;
    bool transient = false;
    bool mandatory = false;
    Multiplicity multiplicity;
    ResolvedType type;
};

// ---------------------------------------------------------------------------
// Class info
// ---------------------------------------------------------------------------
struct ClassInfo final {
    ClassId id;
    ModelId model;
    std::optional<TopicId> topic;
    std::string name;
    std::string qualifiedName;
    ClassKind kind = ClassKind::Class;
    bool abstract = false;
    bool final = false;
    bool generic = false;
    std::optional<ClassId> baseClass;
    std::vector<ClassId> directSubclasses;
    std::optional<DomainId> oidDomain;
    bool noOid = false;
};

} // namespace model
} // namespace ili2db
