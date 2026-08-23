#include "ili2db/model/ModelView.h"

#include "ili2db/core/Error.h"

#include "metamodel/MetaModel.h"
#include "metamodel/MetaModelStore.h"
#include "metamodel/SemanticChecker.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ili2db {
namespace model {

namespace {

using metamodel::AttrOrParam;
using metamodel::Class;
using metamodel::DomainType;
using metamodel::MetaElement;
using metamodel::Model;
using metamodel::Role;
using metamodel::SubModel;
using metamodel::Type;

constexpr const char* kInlineTypeName = "TYPE";

// ---------------------------------------------------------------------------
// FQN helpers
// ---------------------------------------------------------------------------
std::string joinName(const std::string& prefix, const std::string& name) {
    if (prefix.empty()) {
        return name;
    }
    return prefix + "." + name;
}

/// FQN of a package element (Model.Topic.Class / Model.Topic.Domain /
/// Model.Topic.SubTopic). Elements outside a package produce just their name.
std::string elementFqn(const MetaElement* element) {
    std::vector<const MetaElement*> chain;
    const MetaElement* current = element;
    while (current != nullptr) {
        chain.push_back(current);
        current = current->ElementInPackage;
    }
    std::string result;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        result = joinName(result, (*it)->Name);
    }
    return result;
}

const Model* containingModel(const MetaElement* element) {
    const MetaElement* current =
        element != nullptr ? element->ElementInPackage : nullptr;
    while (current != nullptr) {
        if (const auto* model = dynamic_cast<const Model*>(current)) {
            return model;
        }
        current = current->ElementInPackage;
    }
    return nullptr;
}

const SubModel* containingTopic(const MetaElement* element) {
    const MetaElement* current =
        element != nullptr ? element->ElementInPackage : nullptr;
    while (current != nullptr) {
        if (const auto* topic = dynamic_cast<const SubModel*>(current)) {
            return topic;
        }
        current = current->ElementInPackage;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Multiplicity and numeric parsing
// ---------------------------------------------------------------------------
Multiplicity normalizeMultiplicity(const metamodel::Multiplicity& source) {
    Multiplicity result;
    result.min = source.Min < 0 ? 0 : static_cast<std::uint64_t>(source.Min);
    if (source.Max >= 0) {
        result.max = static_cast<std::uint64_t>(source.Max);
    }
    return result;
}

bool parseInteger(std::string_view text, std::int64_t& out) {
    if (text.empty()) {
        return false;
    }
    const char* begin = text.data();
    const char* end = text.data() + text.size();
    const auto [ptr, error] = std::from_chars(begin, end, out);
    return error == std::errc{} && ptr == end;
}

std::uint32_t significantDigits(std::string_view text) {
    const std::size_t point = text.find('.');
    const std::string_view integerPart =
        point == std::string_view::npos ? text : text.substr(0, point);
    std::size_t first = 0;
    while (first < integerPart.size() &&
           (integerPart[first] == '-' || integerPart[first] == '+' ||
            integerPart[first] == '0')) {
        ++first;
    }
    const std::uint32_t integerDigits =
        static_cast<std::uint32_t>(integerPart.size() - first);
    const std::uint32_t fraction =
        point == std::string_view::npos
            ? 0
            : static_cast<std::uint32_t>(text.size() - point - 1);
    return integerDigits + fraction;
}

std::uint32_t fractionDigits(std::string_view text) {
    const std::size_t point = text.find('.');
    if (point == std::string_view::npos) {
        return 0;
    }
    return static_cast<std::uint32_t>(text.size() - point - 1);
}

struct NumericBounds final {
    bool bounded = false;
    bool integral = false;
    std::optional<std::int64_t> minInteger;
    std::optional<std::int64_t> maxInteger;
    std::optional<std::uint32_t> precision;
    std::optional<std::uint32_t> scale;
};

NumericBounds parseNumericBounds(const metamodel::NumType& type) {
    NumericBounds bounds;
    bounds.bounded = !type.Min.empty() || !type.Max.empty();
    if (!bounds.bounded) {
        return bounds;
    }
    const bool minIntegral = type.Min.find('.') == std::string::npos;
    const bool maxIntegral = type.Max.find('.') == std::string::npos;
    bounds.integral = minIntegral && maxIntegral;
    if (bounds.integral) {
        std::int64_t value = 0;
        if (!type.Min.empty() && parseInteger(type.Min, value)) {
            bounds.minInteger = value;
        }
        if (!type.Max.empty() && parseInteger(type.Max, value)) {
            bounds.maxInteger = value;
        }
    } else {
        std::uint32_t precision = 1;
        std::uint32_t scale = 0;
        if (!type.Min.empty()) {
            precision = std::max(precision, significantDigits(type.Min));
            scale = std::max(scale, fractionDigits(type.Min));
        }
        if (!type.Max.empty()) {
            precision = std::max(precision, significantDigits(type.Max));
            scale = std::max(scale, fractionDigits(type.Max));
        }
        bounds.precision = precision;
        bounds.scale = scale;
    }
    return bounds;
}

// ---------------------------------------------------------------------------
// Metamodel walk helpers
// ---------------------------------------------------------------------------
const AttrOrParam* rootAttribute(const AttrOrParam* attribute) {
    const AttrOrParam* root = attribute;
    std::set<const AttrOrParam*> seen;
    while (root != nullptr && root->Extending != nullptr &&
           seen.insert(root).second) {
        root = root->Extending;
    }
    return root;
}

const Role* rootRole(const Role* role) {
    const Role* root = role;
    std::set<const Role*> seen;
    while (root != nullptr && seen.insert(root).second) {
        const auto* base = dynamic_cast<const Role*>(root->Super);
        if (base == nullptr) {
            break;
        }
        root = base;
    }
    return root;
}

const MetaElement* propertyRoot(const MetaElement* property) {
    if (const auto* attribute = dynamic_cast<const AttrOrParam*>(property)) {
        return rootAttribute(attribute);
    }
    if (const auto* role = dynamic_cast<const Role*>(property)) {
        return rootRole(role);
    }
    return property;
}

// Lightweight-association heuristic aligned with iox-cpp
// (IlicModelIndex::standaloneAssociation): a binary association without
// attributes and with at least one role of cardinality 1 is transferred
// embedded and is not a top-level transferable class.
bool standaloneAssociation(const Class& association) {
    if (association.Kind != Class::Association) {
        return true;
    }
    const bool hasAttributes = std::any_of(
        association.ClassAttribute.begin(), association.ClassAttribute.end(),
        [](const AttrOrParam* attribute) {
            return attribute != nullptr && !attribute->Transient;
        });
    if (association.Role.size() > 2U) {
        return true;
    }
    if (association.Role.size() < 2U) {
        return hasAttributes;
    }
    const Role* first = association.Role.front();
    const Role* second = association.Role.back();
    if (first == nullptr || second == nullptr) {
        return hasAttributes;
    }
    const auto maximum = [](const Role& role) {
        return role.Multiplicity.Max;
    };
    const bool firstExactlyOne =
        first->Multiplicity.Min == 1 && maximum(*first) == 1;
    const bool secondExactlyOne =
        second->Multiplicity.Min == 1 && maximum(*second) == 1;
    if (firstExactlyOne || secondExactlyOne) {
        return false;
    }
    if (hasAttributes) {
        return true;
    }
    return (maximum(*first) < 0 || maximum(*first) > 1) &&
           (maximum(*second) < 0 || maximum(*second) > 1);
}

// ---------------------------------------------------------------------------
// Class kind / scalar kind conversions
// ---------------------------------------------------------------------------
ClassKind classKindOf(const Class& klass) {
    switch (klass.Kind) {
    case Class::Structure:
        return ClassKind::Structure;
    case Class::Association:
        return ClassKind::Association;
    case Class::ViewVal:
        return ClassKind::View;
    case Class::ClassVal:
    default:
        return ClassKind::Class;
    }
}

RoleStrongness strongnessOf(const Role& role) {
    switch (role.Strongness) {
    case Role::Aggr:
        return RoleStrongness::Aggregation;
    case Role::Comp:
        return RoleStrongness::Composition;
    case Role::Assoc:
    default:
        return RoleStrongness::Association;
    }
}

GeometryKind geometryKindOf(const metamodel::LineType& line) {
    switch (line.Kind) {
    case metamodel::LineType::Polyline:
        return line.Multi ? GeometryKind::MultiPolyline
                          : GeometryKind::Polyline;
    case metamodel::LineType::DirectedPolyline:
        return line.Multi ? GeometryKind::MultiPolyline
                          : GeometryKind::DirectedPolyline;
    case metamodel::LineType::Surface:
        return line.Multi ? GeometryKind::MultiSurface : GeometryKind::Surface;
    case metamodel::LineType::Area:
        return line.Multi ? GeometryKind::MultiArea : GeometryKind::Area;
    case metamodel::LineType::MultiPolyline:
    case metamodel::LineType::DirectedMultiPolyline:
        return GeometryKind::MultiPolyline;
    case metamodel::LineType::MultiSurface:
        return GeometryKind::MultiSurface;
    case metamodel::LineType::MultiArea:
        return GeometryKind::MultiArea;
    }
    return GeometryKind::Polyline;
}

} // namespace

// ---------------------------------------------------------------------------
// Impl
// ---------------------------------------------------------------------------
struct ModelView::Impl {
    struct PropertyRef final {
        const MetaElement* element = nullptr;
        const Class* owner = nullptr;
        bool role = false;
    };

    explicit Impl(const metamodel::MetaModelStore& store) {
        for (const Model* model : store.models()) {
            modelByName.emplace(model->Name, model);
            indexTopics(model->Element, *model);
        }
        for (const Type* type : store.types()) {
            if (const auto* klass = dynamic_cast<const Class*>(type)) {
                const std::string fqn = elementFqn(klass);
                classByFqn.emplace(fqn, klass);
                classFqn.emplace(klass, fqn);
                classModel.emplace(klass, containingModel(klass));
                classTopic.emplace(klass, containingTopic(klass));
                for (const auto* attribute : klass->ClassAttribute) {
                    if (attribute != nullptr) {
                        registerProperty(attribute, klass, false);
                    }
                }
                for (const auto* role : klass->Role) {
                    if (role != nullptr) {
                        registerProperty(role, klass, true);
                    }
                }
            } else if (const auto* domain =
                           dynamic_cast<const DomainType*>(type)) {
                if (domain->Name != kInlineTypeName &&
                    domain->Name != "Type") {
                    domainFqn.emplace(domain, elementFqn(domain));
                }
            }
        }
    }

    void indexTopics(const std::list<MetaElement*>& elements,
                     const Model& model) {
        for (const MetaElement* element : elements) {
            const auto* topic = dynamic_cast<const SubModel*>(element);
            if (topic == nullptr) {
                continue;
            }
            topicByFqn.emplace(elementFqn(topic), topic);
            topicOwner.emplace(topic, &model);
            topicDataUnit.emplace(topic, topic->_dataunit);
            indexTopics(topic->Element, model);
        }
    }

    /// The OID domain of a class: this compiler stores topic OIDs in the
    /// topic's DataUnit (TopicOid); topic inheritance is followed. Classes
    /// in topics without an OID declaration have no OID (the INTERLIS
    /// STANDARDOID default is not applied by the pinned compiler).
    const DomainType* classOidDomain(const Class* klass) const {
        const SubModel* topic = nullptr;
        const auto topicEntry = classTopic.find(klass);
        if (topicEntry != classTopic.end()) {
            topic = topicEntry->second;
        }
        if (topic == nullptr) {
            return nullptr;
        }
        const auto unitEntry = topicDataUnit.find(topic);
        const metamodel::DataUnit* unit =
            unitEntry != topicDataUnit.end() ? unitEntry->second : nullptr;
        std::set<const metamodel::DataUnit*> seen;
        while (unit != nullptr && seen.insert(unit).second) {
            if (unit->TopicOid != nullptr) {
                return unit->TopicOid;
            }
            unit = dynamic_cast<const metamodel::DataUnit*>(unit->Super);
        }
        return nullptr;
    }

    void registerProperty(const MetaElement* property, const Class* owner,
                          bool role) {
        const auto classEntry = classFqn.find(owner);
        if (classEntry == classFqn.end()) {
            return;
        }
        propertyByFqn.emplace(joinName(classEntry->second, property->Name),
                              PropertyRef{property, owner, role});
    }

    // -- lookups ---------------------------------------------------------
    const Class* requireClass(const ClassId& id) const {
        const auto entry = classByFqn.find(id.value);
        if (entry == classByFqn.end()) {
            ErrorContext context;
            context.classFqn = id.value;
            throw Ili2dbError(ErrorCode::InvalidArgument,
                              "unknown class id '" + id.value + "'",
                              std::move(context));
        }
        return entry->second;
    }

    const PropertyRef& requireProperty(const PropertyId& id) const {
        const auto entry = propertyByFqn.find(id.value);
        if (entry == propertyByFqn.end()) {
            ErrorContext context;
            context.propertyFqn = id.value;
            throw Ili2dbError(ErrorCode::InvalidArgument,
                              "unknown property id '" + id.value + "'",
                              std::move(context));
        }
        return entry->second;
    }

    const Model* requireModel(const ModelId& id) const {
        const auto entry = modelByName.find(id.value);
        if (entry == modelByName.end()) {
            ErrorContext context;
            context.model = id.value;
            throw Ili2dbError(ErrorCode::InvalidArgument,
                              "unknown model id '" + id.value + "'",
                              std::move(context));
        }
        return entry->second;
    }

    // -- transfer order --------------------------------------------------
    /// The FQN owner of a property: attributes belong to their declaring
    /// class; roles (also roles reachable via _roleaccess from a partner
    /// class) belong to their association.
    std::string propertyOwnerFqn(const MetaElement* property,
                                 const std::string& fallbackLevelFqn) const {
        if (const auto* role = dynamic_cast<const Role*>(property)) {
            if (role->Association != nullptr) {
                const auto entry = classFqn.find(role->Association);
                if (entry != classFqn.end()) {
                    return entry->second;
                }
            }
        }
        return fallbackLevelFqn;
    }

    void appendProperty(std::vector<PropertyId>& result,
                        const std::string& ownerFqn,
                        const MetaElement* property) const {
        if (property == nullptr) {
            return;
        }
        // Deduplicate by the ROOT declaration: an EXTENDED attribute or role
        // appears once, at the position of its base declaration.
        const MetaElement* root = propertyRoot(property);
        std::string rootOwnerFqn = ownerFqn;
        if (const auto* attribute = dynamic_cast<const AttrOrParam*>(root)) {
            if (attribute->AttrParent != nullptr) {
                const auto entry = classFqn.find(attribute->AttrParent);
                if (entry != classFqn.end()) {
                    rootOwnerFqn = entry->second;
                }
            }
        } else if (const auto* role = dynamic_cast<const Role*>(root)) {
            if (role->Association != nullptr) {
                const auto entry = classFqn.find(role->Association);
                if (entry != classFqn.end()) {
                    rootOwnerFqn = entry->second;
                }
            }
        }
        const std::string idValue = joinName(rootOwnerFqn, root->Name);
        for (const PropertyId& existing : result) {
            if (existing.value == idValue) {
                return;
            }
        }
        result.emplace_back(idValue);
    }

    /// Class hierarchy in root -> leaf order.
    std::vector<const Class*> hierarchy(const Class& klass) const {
        std::vector<const Class*> chain;
        const Class* current = &klass;
        std::set<const Class*> seen;
        while (current != nullptr && seen.insert(current).second) {
            chain.push_back(current);
            current = dynamic_cast<const Class*>(current->Super);
        }
        std::reverse(chain.begin(), chain.end());
        return chain;
    }

    std::vector<PropertyId> orderedProperties(const Class& klass,
                                              bool includeTransient) const {
        std::vector<PropertyId> result;
        for (const Class* level : hierarchy(klass)) {
            const std::string levelFqn = classFqn.at(level);
            if (level->Kind == Class::Association) {
                for (const auto* role : level->Role) {
                    appendProperty(result,
                                   propertyOwnerFqn(role, levelFqn), role);
                }
                for (const auto* role : level->_roleaccess) {
                    appendProperty(result,
                                   propertyOwnerFqn(role, levelFqn), role);
                }
            }
            for (const auto* attribute : level->ClassAttribute) {
                if (attribute != nullptr &&
                    (includeTransient || !attribute->Transient)) {
                    appendProperty(result, levelFqn, attribute);
                }
            }
            if (level->Kind != Class::Association) {
                for (const auto* role : level->_roleaccess) {
                    appendProperty(result,
                                   propertyOwnerFqn(role, levelFqn), role);
                }
            }
        }
        return result;
    }

    // -- type resolution ---------------------------------------------------
    /// FQN domain id for a resolved type: named domains keep their FQN;
    /// inline definitions have no domain identity here (enumerations get a
    /// property-scoped synthetic id in scalarInfo).
    std::optional<DomainId> domainIdOf(const Type* type,
                                       const std::string& propertyFqn) const {
        if (type == nullptr) {
            return std::nullopt;
        }
        if (type->Name != kInlineTypeName && type->Name != "Type") {
            const auto* domain = dynamic_cast<const DomainType*>(type);
            if (domain != nullptr) {
                const auto entry = domainFqn.find(domain);
                if (entry != domainFqn.end()) {
                    return DomainId(entry->second);
                }
            }
            return DomainId(elementFqn(type));
        }
        (void)propertyFqn;
        return std::nullopt;
    }

    const Type* unwrapInline(const Type* type) const {
        const Type* current = type;
        std::set<const Type*> seen;
        while (current != nullptr && seen.insert(current).second) {
            const auto* domain = dynamic_cast<const DomainType*>(current);
            if (domain == nullptr || domain->Name != kInlineTypeName ||
                domain->Super == nullptr) {
                break;
            }
            const auto* super = dynamic_cast<const Type*>(domain->Super);
            if (super == nullptr) {
                break;
            }
            current = super;
        }
        return current;
    }

    std::string formattedTypeName(const Type* type,
                                  const std::string& propertyFqn) const {
        // 2.4 DATE / TIMEOFDAY / DATETIME resolve to the INTERLIS XMLDate /
        // XMLTime / XMLDateTime formatted domains.
        const Type* current = type;
        std::set<const Type*> seen;
        while (current != nullptr && seen.insert(current).second) {
            if (current->Name == "XMLDate") {
                return "DATE";
            }
            if (current->Name == "XMLTime") {
                return "TIMEOFDAY";
            }
            if (current->Name == "XMLDateTime") {
                return "DATETIME";
            }
            const auto* domain = dynamic_cast<const DomainType*>(current);
            if (domain == nullptr || domain->Super == nullptr) {
                break;
            }
            current = dynamic_cast<const Type*>(domain->Super);
        }
        const auto domainId = domainIdOf(type, propertyFqn);
        if (domainId.has_value()) {
            const std::string& fqn = domainId->value;
            const std::size_t dot = fqn.find_last_of('.');
            return dot == std::string::npos ? fqn : fqn.substr(dot + 1);
        }
        return "FORMAT";
    }

    ScalarTypeInfo scalarInfo(const Type* concrete,
                              const std::string& propertyFqn) const {
        ScalarTypeInfo info;
        info.interlisTypeName =
            const_cast<Type*>(concrete)->getClass();
        info.domain = domainIdOf(concrete, propertyFqn);
        info.kind = ScalarKind::Unknown;
        if (const auto* text = dynamic_cast<const metamodel::TextType*>(
                concrete)) {
            info.kind = ScalarKind::Text;
            switch (text->Kind) {
            case metamodel::TextType::MText:
                info.interlisTypeName = "MTEXT";
                break;
            case metamodel::TextType::NameVal:
                info.interlisTypeName = "NAME";
                break;
            case metamodel::TextType::Uri:
                info.interlisTypeName = "URI";
                break;
            case metamodel::TextType::Text:
            default:
                info.interlisTypeName = "TEXT";
                break;
            }
            if (text->OIDType) {
                info.interlisTypeName =
                    "OID " + info.interlisTypeName;
            }
            if (text->MaxLength > 0) {
                info.maxLength =
                    static_cast<std::uint32_t>(text->MaxLength);
            }
            return info;
        }
        if (dynamic_cast<const metamodel::BooleanType*>(concrete) != nullptr) {
            info.kind = ScalarKind::Boolean;
            info.interlisTypeName = "BOOLEAN";
            return info;
        }
        if (const auto* formatted =
                dynamic_cast<const metamodel::FormattedType*>(concrete)) {
            (void)formatted;
            info.kind = ScalarKind::Formatted;
            info.interlisTypeName = formattedTypeName(concrete, propertyFqn);
            return info;
        }        if (const auto* numeric =
                dynamic_cast<const metamodel::NumType*>(concrete)) {
            const NumericBounds bounds = parseNumericBounds(*numeric);
            if (!bounds.bounded) {
                info.kind = ScalarKind::Double;
            } else if (bounds.integral) {
                info.kind = ScalarKind::Integer;
                info.minInteger = bounds.minInteger;
                info.maxInteger = bounds.maxInteger;
            } else {
                info.kind = ScalarKind::Decimal;
                info.precision = bounds.precision;
                info.scale = bounds.scale;
            }
            info.interlisTypeName = "NUMERIC";
            return info;
        }
        if (dynamic_cast<const metamodel::EnumType*>(concrete) != nullptr) {
            info.kind = ScalarKind::Enumeration;
            if (info.domain.has_value()) {
                const std::string& fqn = info.domain->value;
                const std::size_t dot = fqn.find_last_of('.');
                info.interlisTypeName =
                    dot == std::string::npos ? fqn : fqn.substr(dot + 1);
            } else {
                // Inline enumeration: property-scoped stable identity.
                info.domain = DomainId(propertyFqn + ":" + kInlineTypeName);
                info.interlisTypeName = "ENUMERATION";
            }
            return info;
        }
        if (const auto* blackbox =
                dynamic_cast<const metamodel::BlackboxType*>(concrete)) {
            if (blackbox->Kind == metamodel::BlackboxType::Xml) {
                info.kind = ScalarKind::Xml;
                info.interlisTypeName = "XML";
            } else {
                info.kind = ScalarKind::Binary;
                info.interlisTypeName = "BINARY";
            }
            return info;
        }
        // Unknown/unsupported constructs are reported, not silently dropped;
        // the mapping layer fails closed on them later.
        info.kind = ScalarKind::Unknown;
        info.interlisTypeName = const_cast<Type*>(concrete)->getClass();
        return info;
    }

    GeometryInfo geometryInfoOf(const Type* concrete,
                                const std::string& propertyFqn) const {
        GeometryInfo info;
        if (const auto* coord =
                dynamic_cast<const metamodel::CoordType*>(concrete)) {
            info.kind =
                coord->Multi ? GeometryKind::MultiCoord : GeometryKind::Coord;
            info.dimension =
                coord->Axis.empty() ? 2
                                    : static_cast<int>(coord->Axis.size());
            info.coordinateDomain = domainIdOf(coord, propertyFqn);
            return info;
        }
        if (const auto* line =
                dynamic_cast<const metamodel::LineType*>(concrete)) {
            info.kind = geometryKindOf(*line);
            if (line->CoordType != nullptr &&
                !line->CoordType->Axis.empty()) {
                info.dimension =
                    static_cast<int>(line->CoordType->Axis.size());
            }
            info.coordinateDomain =
                domainIdOf(line->CoordType, propertyFqn);
            if (!line->MaxOverlap.empty()) {
                char* end = nullptr;
                const double overlap =
                    std::strtod(line->MaxOverlap.c_str(), &end);
                if (end != line->MaxOverlap.c_str()) {
                    info.maxOverlap = overlap;
                }
            }
            for (const auto* form : line->LineForm) {
                if (form == nullptr) {
                    continue;
                }
                if (form->Name == "ARCS") {
                    info.hasArcs = true;
                } else if (form->Name != "STRAIGHTS") {
                    info.hasCustomLineForms = true;
                }
            }
            info.hasLineAttributes = line->LAStructure != nullptr;
            return info;
        }
        return info;
    }

    ReferenceInfo referenceInfoOf(const metamodel::ReferenceType& reference,
                                  const std::string& propertyFqn) const {
        ReferenceInfo info;
        info.external = reference.External;
        std::vector<ClassId> targets;
        const auto appendTarget = [&targets, this](const Class* klass) {
            if (klass == nullptr) {
                return;
            }
            const auto entry = classFqn.find(klass);
            if (entry != classFqn.end()) {
                targets.emplace_back(entry->second);
            }
        };
        appendTarget(reference._baseclass);
        for (const Class* restricted : reference._classrestriction) {
            appendTarget(restricted);
        }
        info.targetClasses = std::move(targets);
        (void)propertyFqn;
        return info;
    }

    ResolvedType resolveType(const Type* declared,
                             const std::string& propertyFqn) const {
        ResolvedType result;
        if (const auto* multi = dynamic_cast<const metamodel::MultiValue*>(
                declared)) {
            CollectionTypeInfo collection;
            collection.ordered = multi->Ordered;
            collection.multiplicity =
                normalizeMultiplicity(multi->Multiplicity);
            collection.elementType = std::make_shared<const ResolvedType>(
                resolveType(multi->BaseType, propertyFqn));
            result.value = std::move(collection);
            return result;
        }
        const Type* concrete = unwrapInline(declared);
        if (concrete == nullptr) {
            ScalarTypeInfo unknown;
            unknown.kind = ScalarKind::Unknown;
            unknown.interlisTypeName = "UNKNOWN";
            result.value = std::move(unknown);
            return result;
        }
        if (const auto* role = dynamic_cast<const Role*>(concrete)) {
            ReferenceInfo info = referenceInfoOf(*role, propertyFqn);
            info.embedded = role->EmbeddedTransfer;
            info.ordered = role->Ordered;
            info.strongness = strongnessOf(*role);
            result.value = std::move(info);
            return result;
        }
        if (dynamic_cast<const metamodel::ReferenceType*>(concrete) !=
            nullptr) {
            result.value = referenceInfoOf(
                *dynamic_cast<const metamodel::ReferenceType*>(concrete),
                propertyFqn);
            return result;
        }
        if (dynamic_cast<const metamodel::CoordType*>(concrete) != nullptr ||
            dynamic_cast<const metamodel::LineType*>(concrete) != nullptr) {
            result.value = geometryInfoOf(concrete, propertyFqn);
            return result;
        }
        if (const auto* structure = dynamic_cast<const Class*>(concrete)) {
            if (structure->Kind == Class::Structure) {
                const auto entry = classFqn.find(structure);
                if (entry != classFqn.end()) {
                    result.value =
                        StructureTypeInfo{ClassId(entry->second)};
                    return result;
                }
            }
            ScalarTypeInfo unknown;
            unknown.kind = ScalarKind::Unknown;
            unknown.interlisTypeName = "CLASS";
            result.value = std::move(unknown);
            return result;
        }
        result.value = scalarInfo(concrete, propertyFqn);
        return result;
    }

    const metamodel::CoordType* coordTypeOf(const PropertyRef& property) const {
        const Type* declared = nullptr;
        if (property.role) {
            const auto* role = dynamic_cast<const Role*>(property.element);
            if (role != nullptr) {
                declared = role;
            }
        } else {
            const auto* attribute =
                dynamic_cast<const AttrOrParam*>(property.element);
            if (attribute != nullptr) {
                declared = attribute->Type;
            }
        }
        if (declared == nullptr) {
            return nullptr;
        }
        const Type* current = declared;
        if (const auto* multi = dynamic_cast<const metamodel::MultiValue*>(
                current)) {
            current = multi->BaseType;
        }
        current = unwrapInline(current);
        if (const auto* coord =
                dynamic_cast<const metamodel::CoordType*>(current)) {
            return coord;
        }
        if (const auto* line =
                dynamic_cast<const metamodel::LineType*>(current)) {
            return line->CoordType;
        }
        return nullptr;
    }

    /// EPSG code from a "epsg" meta attribute (!!@ epsg=<code>) on the
    /// element or its containing model; 0 when absent/invalid.
    int epsgOf(const MetaElement* element) const {
        for (const auto* attribute : element->MetaAttribute) {
            if (attribute != nullptr && attribute->Name == "epsg") {
                try {
                    const int code = std::stoi(attribute->Value);
                    return code > 0 ? code : 0;
                } catch (const std::exception&) {
                    return 0;
                }
            }
        }
        const Model* model = containingModel(element);
        if (model != nullptr) {
            for (const auto* attribute : model->MetaAttribute) {
                if (attribute != nullptr && attribute->Name == "epsg") {
                    try {
                        const int code = std::stoi(attribute->Value);
                        return code > 0 ? code : 0;
                    } catch (const std::exception&) {
                        return 0;
                    }
                }
            }
        }
        return 0;
    }

    /// EPSG fallback through the owning class of a property (inline
    /// coordinate types carry no package context of their own).
    int epsgOfOwner(const PropertyRef& property) const {
        const auto classEntry = classFqn.find(property.owner);
        if (classEntry == classFqn.end()) {
            return 0;
        }
        for (const auto* attribute : property.owner->MetaAttribute) {
            if (attribute != nullptr && attribute->Name == "epsg") {
                try {
                    const int code = std::stoi(attribute->Value);
                    return code > 0 ? code : 0;
                } catch (const std::exception&) {
                    return 0;
                }
            }
        }
        const Model* model = containingModel(property.owner);
        if (model != nullptr) {
            for (const auto* attribute : model->MetaAttribute) {
                if (attribute != nullptr && attribute->Name == "epsg") {
                    try {
                        const int code = std::stoi(attribute->Value);
                        return code > 0 ? code : 0;
                    } catch (const std::exception&) {
                        return 0;
                    }
                }
            }
        }
        return 0;
    }

    // -- info builders -----------------------------------------------------
    ClassInfo buildClassInfo(const Class& klass) const {
        ClassInfo info;
        info.id = ClassId(classFqn.at(&klass));
        info.name = klass.Name;
        info.qualifiedName = info.id.value;
        if (const auto model = classModel.find(&klass);
            model != classModel.end() && model->second != nullptr) {
            info.model = ModelId(model->second->Name);
        }
        if (const auto topic = classTopic.find(&klass);
            topic != classTopic.end() && topic->second != nullptr) {
            info.topic = TopicId(elementFqn(topic->second));
        }
        info.kind = classKindOf(klass);
        info.abstract = klass.Abstract;
        info.final = klass.Final;
        info.generic = klass.Generic;
        if (klass.Super != nullptr) {
            const auto* base = dynamic_cast<const Class*>(klass.Super);
            if (base != nullptr) {
                const auto entry = classFqn.find(base);
                if (entry != classFqn.end()) {
                    info.baseClass = ClassId(entry->second);
                }
            }
        }
        for (const auto* sub : klass.Sub) {
            const auto* subClass = dynamic_cast<const Class*>(sub);
            if (subClass == nullptr) {
                continue;
            }
            const auto entry = classFqn.find(subClass);
            if (entry != classFqn.end()) {
                info.directSubclasses.emplace_back(entry->second);
            }
        }
        std::sort(info.directSubclasses.begin(), info.directSubclasses.end());
        if (const DomainType* oidDomain = classOidDomain(&klass)) {
            info.oidDomain = DomainId(elementFqn(oidDomain));
        }
        info.noOid = klass.NoOid;
        return info;
    }

    bool isUuidOid(const DomainType* oid) const {
        const DomainType* current = oid;
        std::set<const DomainType*> seen;
        while (current != nullptr && seen.insert(current).second) {
            if (current->Name == "UUIDOID") {
                return true;
            }
            if (current->Super == nullptr) {
                break;
            }
            current = dynamic_cast<const DomainType*>(current->Super);
        }
        return false;
    }

    PropertyInfo buildPropertyInfo(const PropertyRef& property) const {
        PropertyInfo info;
        const std::string ownerFqn = classFqn.at(property.owner);
        info.owner = ClassId(ownerFqn);
        info.name = property.element->Name;
        info.qualifiedName = joinName(ownerFqn, info.name);
        info.id = PropertyId(info.qualifiedName);
        if (property.role) {
            const auto* role =
                dynamic_cast<const Role*>(property.element);
            info.kind = PropertyKind::Role;
            ReferenceInfo reference;
            reference.embedded =
                role != nullptr && role->EmbeddedTransfer;
            reference.ordered = role != nullptr && role->Ordered;
            if (role != nullptr) {
                reference.strongness = strongnessOf(*role);
                reference.targetClasses =
                    referenceInfoOf(*role, info.qualifiedName)
                        .targetClasses;
                info.multiplicity =
                    normalizeMultiplicity(
                        metamodel::effectiveRoleCardinality(
                            const_cast<Role*>(role)));
            }
            info.type.value = std::move(reference);
        } else {
            const auto* attribute =
                dynamic_cast<const AttrOrParam*>(property.element);
            info.kind = PropertyKind::Attribute;
            info.transient =
                attribute != nullptr && attribute->Transient;
            if (attribute != nullptr && attribute->Type != nullptr) {
                info.multiplicity = normalizeMultiplicity(
                    metamodel::attributeCardinality(
                        const_cast<Type*>(attribute->Type)));
                info.type =
                    resolveType(attribute->Type, info.qualifiedName);
            }
        }
        info.mandatory = info.multiplicity.min > 0;
        return info;
    }

    std::map<std::string, const Model*> modelByName;
    std::map<std::string, const SubModel*> topicByFqn;
    std::map<const SubModel*, const Model*> topicOwner;
    std::map<const SubModel*, const metamodel::DataUnit*> topicDataUnit;
    std::map<std::string, const Class*> classByFqn;
    std::map<const Class*, std::string> classFqn;
    std::map<const Class*, const Model*> classModel;
    std::map<const Class*, const SubModel*> classTopic;
    std::map<const metamodel::DomainType*, std::string> domainFqn;
    std::map<std::string, PropertyRef> propertyByFqn;
};

// ---------------------------------------------------------------------------
// ModelView
// ---------------------------------------------------------------------------
ModelView::ModelView(const metamodel::MetaModelStore& store)
    : impl_(std::make_unique<Impl>(store)) {}

ModelView::~ModelView() = default;

std::vector<ModelId> ModelView::models() const {
    std::vector<ModelId> result;
    result.reserve(impl_->modelByName.size());
    for (const auto& entry : impl_->modelByName) {
        result.emplace_back(entry.first);
    }
    return result;
}

std::vector<TopicId> ModelView::topics(ModelId model) const {
    impl_->requireModel(model);
    std::vector<TopicId> result;
    for (const auto& entry : impl_->topicByFqn) {
        const auto owner = impl_->topicOwner.find(entry.second);
        if (owner != impl_->topicOwner.end() &&
            owner->second->Name == model.value) {
            result.emplace_back(entry.first);
        }
    }
    return result;
}

std::vector<ClassId> ModelView::classes() const {
    std::vector<ClassId> result;
    result.reserve(impl_->classByFqn.size());
    for (const auto& entry : impl_->classByFqn) {
        result.emplace_back(entry.first);
    }
    return result;
}

std::vector<ClassId> ModelView::transferableClasses() const {
    std::vector<ClassId> result;
    for (const auto& entry : impl_->classByFqn) {
        const Class* klass = entry.second;
        bool transferable =
            !klass->Abstract && klass->Kind != Class::Structure;
        if (transferable) {
            if (const auto* view =
                    dynamic_cast<const metamodel::View*>(klass)) {
                transferable = !view->Transient;
            }
            if (transferable && klass->Kind == Class::Association) {
                transferable = standaloneAssociation(*klass);
            }
        }
        if (transferable) {
            result.emplace_back(entry.first);
        }
    }
    return result;
}

ClassInfo ModelView::classInfo(ClassId classId) const {
    return impl_->buildClassInfo(*impl_->requireClass(classId));
}

PropertyInfo ModelView::propertyInfo(PropertyId propertyId) const {
    return impl_->buildPropertyInfo(impl_->requireProperty(propertyId));
}

OidInfo ModelView::oidInfo(ClassId classId) const {
    const Class* klass = impl_->requireClass(classId);
    OidInfo info;
    if (const DomainType* oidDomain = impl_->classOidDomain(klass)) {
        info.domain = DomainId(elementFqn(oidDomain));
        info.uuid = impl_->isUuidOid(oidDomain);
    }
    return info;
}

std::vector<PropertyId> ModelView::declaredProperties(ClassId classId) const {
    const Class* klass = impl_->requireClass(classId);
    std::vector<PropertyId> result;
    const std::string fqn = impl_->classFqn.at(klass);
    if (klass->Kind == Class::Association) {
        for (const auto* role : klass->Role) {
            impl_->appendProperty(result, impl_->propertyOwnerFqn(role, fqn),
                                  role);
        }
        for (const auto* role : klass->_roleaccess) {
            impl_->appendProperty(result, impl_->propertyOwnerFqn(role, fqn),
                                  role);
        }
    }
    for (const auto* attribute : klass->ClassAttribute) {
        impl_->appendProperty(result, fqn, attribute);
    }
    if (klass->Kind != Class::Association) {
        for (const auto* role : klass->_roleaccess) {
            impl_->appendProperty(result, impl_->propertyOwnerFqn(role, fqn),
                                  role);
        }
    }
    return result;
}

std::vector<PropertyId> ModelView::transferProperties(ClassId classId) const {
    const Class* klass = impl_->requireClass(classId);
    return impl_->orderedProperties(*klass, false);
}

std::vector<PropertyId> ModelView::allProperties(ClassId classId) const {
    const Class* klass = impl_->requireClass(classId);
    return impl_->orderedProperties(*klass, true);
}

std::string ModelView::modelVersion(ModelId modelId) const {
    const Model* model = impl_->requireModel(modelId);
    return model->iliVersion;
}

std::vector<ClassId> ModelView::inheritanceChain(ClassId classId) const {
    const Class* klass = impl_->requireClass(classId);
    std::vector<ClassId> result;
    for (const Class* level : impl_->hierarchy(*klass)) {
        result.emplace_back(impl_->classFqn.at(level));
    }
    return result;
}

bool ModelView::isSubclassOf(ClassId child, ClassId base) const {
    const Class* childClass = impl_->requireClass(child);
    const Class* baseClass = impl_->requireClass(base);
    for (const Class* level : impl_->hierarchy(*childClass)) {
        if (level == baseClass) {
            return true;
        }
    }
    return false;
}

std::vector<ClassId> ModelView::concreteReferenceTargets(
    PropertyId propertyId) const {
    const auto& property = impl_->requireProperty(propertyId);
    const PropertyInfo info = impl_->buildPropertyInfo(property);
    const auto* reference = std::get_if<ReferenceInfo>(&info.type.value);
    if (reference == nullptr) {
        return {};
    }
    std::vector<ClassId> result;
    std::set<ClassId> seen;
    // Reference targets expand transitively: every concrete descendant of
    // the declared target class is a valid target (polymorphic references).
    const auto addClass = [&](const ClassId& id, const auto& self) -> void {
        const Class* klass = impl_->classByFqn.at(id.value);
        if (!klass->Abstract && seen.insert(id).second) {
            result.push_back(id);
        }
        for (const auto* sub : klass->Sub) {
            const auto* subClass = dynamic_cast<const Class*>(sub);
            if (subClass == nullptr) {
                continue;
            }
            const auto entry = impl_->classFqn.find(subClass);
            if (entry != impl_->classFqn.end()) {
                self(ClassId(entry->second), self);
            }
        }
    };
    for (const ClassId& target : reference->targetClasses) {
        addClass(target, addClass);
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::optional<CrsInfo> ModelView::crs(
    PropertyId propertyId, const GenericBindingSet& bindings) const {
    const auto& property = impl_->requireProperty(propertyId);
    const metamodel::CoordType* coord = impl_->coordTypeOf(property);
    if (coord == nullptr) {
        return std::nullopt;
    }
    CrsInfo info;
    // EPSG binding from the "epsg" meta attribute convention
    // (!!@ epsg=<code>) on the coordinate domain, the owning class or the
    // containing model; the mapping layer applies its default-crs option
    // as fallback.
    info.code = impl_->epsgOf(coord);
    if (info.code == 0) {
        info.code = impl_->epsgOfOwner(property);
    }
    if (info.code > 0) {
        info.authority = "EPSG";
    }
    if (coord->GenericDef != nullptr) {
        const auto domainId =
            impl_->domainIdOf(coord, propertyId.value);
        if (!domainId.has_value()) {
            return std::nullopt;
        }
        const auto binding = bindings.domainBindings.find(*domainId);
        if (binding == bindings.domainBindings.end()) {
            return std::nullopt;  // deferred generic without binding
        }
        info.coordinateDomain = binding->second;
        return info;
    }
    info.coordinateDomain = impl_->domainIdOf(coord, propertyId.value);
    return info;
}

std::optional<ClassId> ModelView::findClass(
    std::string_view qualifiedName) const {
    const auto entry = impl_->classByFqn.find(std::string(qualifiedName));
    if (entry == impl_->classByFqn.end()) {
        return std::nullopt;
    }
    return ClassId(entry->first);
}

std::optional<PropertyId> ModelView::findProperty(
    ClassId classId, std::string_view name) const {
    const Class* klass = impl_->requireClass(classId);
    for (const Class* level : impl_->hierarchy(*klass)) {
        const std::string candidate =
            joinName(impl_->classFqn.at(level), std::string(name));
        if (impl_->propertyByFqn.count(candidate) != 0) {
            const auto& entry = impl_->propertyByFqn.at(candidate);
            const MetaElement* root = propertyRoot(entry.element);
            return PropertyId(
                joinName(impl_->classFqn.at(level), root->Name));
        }
    }
    return std::nullopt;
}

} // namespace model
} // namespace ili2db
