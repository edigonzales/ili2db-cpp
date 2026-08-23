#pragma once

// ModelView — stable C++ query layer over the ilic metamodel
// (08-class-and-api-specification.md §B.10).
//
// Lifetime rules (02-architecture.md §4.1): ModelView does NOT own the
// metamodel. The associated metamodel::MetaModelStore instance must outlive
// the ModelView. The public API exposes only stable IDs and value objects;
// non-owning metamodel pointers are strictly internal (Impl).

#include "ili2db/model/Types.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace metamodel {
class MetaModelStore;
}

namespace ili2db {
namespace model {

class ModelView final {
public:
    explicit ModelView(const metamodel::MetaModelStore& store);
    ~ModelView();

    ModelView(const ModelView&) = delete;
    ModelView& operator=(const ModelView&) = delete;

    // ------------------------------------------------------------------
    // Elements
    // ------------------------------------------------------------------
    std::vector<ModelId> models() const;
    std::vector<TopicId> topics(ModelId model) const;
    std::vector<ClassId> classes() const;
    std::vector<ClassId> transferableClasses() const;

    ClassInfo classInfo(ClassId classId) const;
    PropertyInfo propertyInfo(PropertyId propertyId) const;
    OidInfo oidInfo(ClassId classId) const;

    /// INTERLIS version of a model ("2.3"/"2.4"), as recorded by the
    /// compiler; empty when not determinable.
    std::string modelVersion(ModelId modelId) const;

    std::vector<PropertyId> declaredProperties(ClassId classId) const;
    /// Inherited attributes and roles in normative transfer order,
    /// excluding transient properties.
    std::vector<PropertyId> transferProperties(ClassId classId) const;
    /// Inherited attributes and roles in normative order, including
    /// transient properties (inspection view).
    std::vector<PropertyId> allProperties(ClassId classId) const;

    std::vector<ClassId> inheritanceChain(ClassId classId) const;
    bool isSubclassOf(ClassId child, ClassId base) const;

    /// Expands abstract reference target classes into their concrete
    /// subclasses; result is deduplicated and sorted by ClassId.
    std::vector<ClassId> concreteReferenceTargets(PropertyId propertyId) const;

    std::optional<CrsInfo> crs(PropertyId propertyId,
                               const GenericBindingSet& bindings = {}) const;

    std::optional<ClassId> findClass(std::string_view qualifiedName) const;
    std::optional<PropertyId> findProperty(ClassId classId,
                                           std::string_view name) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace model
} // namespace ili2db
