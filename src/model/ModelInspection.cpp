#include "ili2db/model/ModelInspection.h"

#include "ili2db/model/ModelView.h"

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace ili2db {
namespace model {

namespace {

constexpr const char* kImplicitBaseModel = "INTERLIS";

// ---------------------------------------------------------------------------
// Minimal deterministic JSON writer (no third-party dependency).
// ---------------------------------------------------------------------------
std::string jsonEscape(std::string_view input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (const char c : input) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof(buffer), "\\u%04x",
                              static_cast<unsigned>(c));
                out += buffer;
            } else {
                out += c;
            }
            break;
        }
    }
    return out;
}

class Writer final {
public:
    std::string take() { return std::move(buffer_); }

    void newlineIndent() {
        buffer_ += '\n';
        buffer_.append(static_cast<std::size_t>(depth_) * 2, ' ');
    }

    void raw(std::string_view value) { buffer_ += value; }
    void string(std::string_view value) {
        buffer_ += '"';
        buffer_ += jsonEscape(value);
        buffer_ += '"';
    }
    void null() { buffer_ += "null"; }
    void boolean(bool value) { buffer_ += value ? "true" : "false"; }

    void number(std::uint64_t value) { buffer_ += std::to_string(value); }

    void numberSigned(std::int64_t value) {
        buffer_ += std::to_string(value);
    }

    void number(double value) {
        char buffer[64];
        const auto [ptr, error] =
            std::to_chars(buffer, buffer + sizeof(buffer), value);
        if (error == std::errc{}) {
            buffer_.append(buffer, ptr);
        } else {
            buffer_ += "0";
        }
    }

    int depth_ = 0;

private:
    std::string buffer_;
};

class ObjectScope final {
public:
    explicit ObjectScope(Writer& writer) : writer_(writer) {
        writer_.raw("{");
        ++writer_.depth_;
    }
    ~ObjectScope() {
        --writer_.depth_;
        writer_.newlineIndent();
        writer_.raw("}");
    }
    void next() {
        if (!first_) {
            writer_.raw(",");
        }
        writer_.newlineIndent();
        first_ = false;
    }

private:
    Writer& writer_;
    bool first_ = true;
};

class ArrayScope final {
public:
    explicit ArrayScope(Writer& writer) : writer_(writer) {
        writer_.raw("[");
        ++writer_.depth_;
    }
    ~ArrayScope() {
        --writer_.depth_;
        writer_.newlineIndent();
        writer_.raw("]");
    }
    void next() {
        if (!first_) {
            writer_.raw(",");
        }
        writer_.newlineIndent();
        first_ = false;
    }

private:
    Writer& writer_;
    bool first_ = true;
};

// ---------------------------------------------------------------------------
// Enum name helpers
// ---------------------------------------------------------------------------
const char* classKindName(ClassKind kind) {
    switch (kind) {
    case ClassKind::Structure:
        return "structure";
    case ClassKind::Association:
        return "association";
    case ClassKind::View:
        return "view";
    case ClassKind::Class:
    default:
        return "class";
    }
}

const char* propertyKindName(PropertyKind kind) {
    return kind == PropertyKind::Role ? "role" : "attribute";
}

const char* scalarKindName(ScalarKind kind) {
    switch (kind) {
    case ScalarKind::Boolean:
        return "boolean";
    case ScalarKind::Integer:
        return "integer";
    case ScalarKind::Decimal:
        return "decimal";
    case ScalarKind::Double:
        return "double";
    case ScalarKind::Text:
        return "text";
    case ScalarKind::Formatted:
        return "formatted";
    case ScalarKind::Enumeration:
        return "enumeration";
    case ScalarKind::Uuid:
        return "uuid";
    case ScalarKind::Xml:
        return "xml";
    case ScalarKind::Binary:
        return "binary";
    case ScalarKind::Unknown:
    default:
        return "unknown";
    }
}

const char* geometryKindName(GeometryKind kind) {
    switch (kind) {
    case GeometryKind::Coord:
        return "coord";
    case GeometryKind::MultiCoord:
        return "multiCoord";
    case GeometryKind::Polyline:
        return "polyline";
    case GeometryKind::DirectedPolyline:
        return "directedPolyline";
    case GeometryKind::MultiPolyline:
        return "multiPolyline";
    case GeometryKind::Surface:
        return "surface";
    case GeometryKind::Area:
        return "area";
    case GeometryKind::MultiSurface:
        return "multiSurface";
    case GeometryKind::MultiArea:
        return "multiArea";
    }
    return "coord";
}

const char* strongnessName(RoleStrongness strongness) {
    switch (strongness) {
    case RoleStrongness::Aggregation:
        return "aggregation";
    case RoleStrongness::Composition:
        return "composition";
    case RoleStrongness::Association:
    default:
        return "association";
    }
}

// ---------------------------------------------------------------------------
// Serializers
// ---------------------------------------------------------------------------
void writeMultiplicity(Writer& writer, const Multiplicity& multiplicity) {
    ObjectScope object(writer);
    object.next();
    writer.raw("\"min\": ");
    writer.number(multiplicity.min);
    object.next();
    writer.raw("\"max\": ");
    if (multiplicity.max.has_value()) {
        writer.number(*multiplicity.max);
    } else {
        writer.null();
    }
}

void writeScalarType(Writer& writer, const ScalarTypeInfo& scalar) {
    ObjectScope object(writer);
    object.next();
    writer.raw("\"kind\": \"scalar\"");
    object.next();
    writer.raw("\"scalarKind\": ");
    writer.string(scalarKindName(scalar.kind));
    object.next();
    writer.raw("\"maxLength\": ");
    if (scalar.maxLength.has_value()) {
        writer.number(static_cast<std::uint64_t>(*scalar.maxLength));
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"minInteger\": ");
    if (scalar.minInteger.has_value()) {
        writer.numberSigned(*scalar.minInteger);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"maxInteger\": ");
    if (scalar.maxInteger.has_value()) {
        writer.numberSigned(*scalar.maxInteger);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"precision\": ");
    if (scalar.precision.has_value()) {
        writer.number(static_cast<std::uint64_t>(*scalar.precision));
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"scale\": ");
    if (scalar.scale.has_value()) {
        writer.number(static_cast<std::uint64_t>(*scalar.scale));
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"domain\": ");
    if (scalar.domain.has_value()) {
        writer.string(scalar.domain->value);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"interlisTypeName\": ");
    writer.string(scalar.interlisTypeName);
}

void writeGeometryType(Writer& writer, const GeometryInfo& geometry) {
    ObjectScope object(writer);
    object.next();
    writer.raw("\"kind\": \"geometry\"");
    object.next();
    writer.raw("\"geometryKind\": ");
    writer.string(geometryKindName(geometry.kind));
    object.next();
    writer.raw("\"dimension\": ");
    writer.number(static_cast<std::uint64_t>(geometry.dimension));
    object.next();
    writer.raw("\"coordinateDomain\": ");
    if (geometry.coordinateDomain.has_value()) {
        writer.string(geometry.coordinateDomain->value);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"maxOverlap\": ");
    if (geometry.maxOverlap.has_value()) {
        writer.number(*geometry.maxOverlap);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"hasArcs\": ");
    writer.boolean(geometry.hasArcs);
    object.next();
    writer.raw("\"hasCustomLineForms\": ");
    writer.boolean(geometry.hasCustomLineForms);
    object.next();
    writer.raw("\"hasLineAttributes\": ");
    writer.boolean(geometry.hasLineAttributes);
}

void writeReferenceType(Writer& writer, const ReferenceInfo& reference) {
    ObjectScope object(writer);
    object.next();
    writer.raw("\"kind\": \"reference\"");
    object.next();
    writer.raw("\"external\": ");
    writer.boolean(reference.external);
    object.next();
    writer.raw("\"embedded\": ");
    writer.boolean(reference.embedded);
    object.next();
    writer.raw("\"ordered\": ");
    writer.boolean(reference.ordered);
    object.next();
    writer.raw("\"strongness\": ");
    writer.string(strongnessName(reference.strongness));
    object.next();
    writer.raw("\"targetClasses\": ");
    {
        ArrayScope array(writer);
        for (const ClassId& target : reference.targetClasses) {
            array.next();
            writer.string(target.value);
        }
    }
}

void writeResolvedType(Writer& writer, const ResolvedType& type) {
    if (const auto* scalar = std::get_if<ScalarTypeInfo>(&type.value)) {
        writeScalarType(writer, *scalar);
    } else if (const auto* geometry =
                   std::get_if<GeometryInfo>(&type.value)) {
        writeGeometryType(writer, *geometry);
    } else if (const auto* reference =
                   std::get_if<ReferenceInfo>(&type.value)) {
        writeReferenceType(writer, *reference);
    } else if (const auto* structure =
                   std::get_if<StructureTypeInfo>(&type.value)) {
        ObjectScope object(writer);
        object.next();
        writer.raw("\"kind\": \"structure\"");
        object.next();
        writer.raw("\"structureClass\": ");
        writer.string(structure->structureClass.value);
    } else if (const auto* collection =
                   std::get_if<CollectionTypeInfo>(&type.value)) {
        ObjectScope object(writer);
        object.next();
        writer.raw("\"kind\": \"collection\"");
        object.next();
        writer.raw("\"ordered\": ");
        writer.boolean(collection->ordered);
        object.next();
        writer.raw("\"multiplicity\": ");
        writeMultiplicity(writer, collection->multiplicity);
        object.next();
        writer.raw("\"elementType\": ");
        if (collection->elementType != nullptr) {
            writeResolvedType(writer, *collection->elementType);
        } else {
            writer.null();
        }
    } else {
        ObjectScope object(writer);
        object.next();
        writer.raw("\"kind\": \"unknown\"");
    }
}

void writeProperty(Writer& writer,
                   const ModelInspection::PropertyEntry& property) {
    ObjectScope object(writer);
    object.next();
    writer.raw("\"id\": ");
    writer.string(property.id);
    object.next();
    writer.raw("\"name\": ");
    writer.string(property.name);
    object.next();
    writer.raw("\"kind\": ");
    writer.string(propertyKindName(property.kind));
    object.next();
    writer.raw("\"transient\": ");
    writer.boolean(property.transient);
    object.next();
    writer.raw("\"mandatory\": ");
    writer.boolean(property.mandatory);
    object.next();
    writer.raw("\"multiplicity\": ");
    writeMultiplicity(writer, property.multiplicity);
    object.next();
    writer.raw("\"type\": ");
    writeResolvedType(writer, property.type);
}

void writeClass(Writer& writer,
                const ModelInspection::ClassEntry& klass) {
    ObjectScope object(writer);
    object.next();
    writer.raw("\"id\": ");
    writer.string(klass.id);
    object.next();
    writer.raw("\"name\": ");
    writer.string(klass.name);
    object.next();
    writer.raw("\"qualifiedName\": ");
    writer.string(klass.qualifiedName);
    object.next();
    writer.raw("\"kind\": ");
    writer.string(classKindName(klass.kind));
    object.next();
    writer.raw("\"abstract\": ");
    writer.boolean(klass.abstract);
    object.next();
    writer.raw("\"final\": ");
    writer.boolean(klass.final);
    object.next();
    writer.raw("\"generic\": ");
    writer.boolean(klass.generic);
    object.next();
    writer.raw("\"baseClass\": ");
    if (klass.baseClass.has_value()) {
        writer.string(*klass.baseClass);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"directSubclasses\": ");
    {
        ArrayScope array(writer);
        for (const std::string& sub : klass.directSubclasses) {
            array.next();
            writer.string(sub);
        }
    }
    object.next();
    writer.raw("\"oid\": ");
    if (klass.oidDomain.has_value()) {
        ObjectScope oid(writer);
        oid.next();
        writer.raw("\"domain\": ");
        writer.string(*klass.oidDomain);
        oid.next();
        writer.raw("\"uuid\": ");
        writer.boolean(klass.oidUuid);
    } else {
        writer.null();
    }
    object.next();
    writer.raw("\"noOid\": ");
    writer.boolean(klass.noOid);
    object.next();
    writer.raw("\"properties\": ");
    {
        ArrayScope array(writer);
        for (const auto& property : klass.properties) {
            array.next();
            writeProperty(writer, property);
        }
    }
}

// ---------------------------------------------------------------------------
// Build
// ---------------------------------------------------------------------------
ModelInspection::ClassEntry buildClassEntry(const ModelView& view,
                                            const ClassInfo& info) {
    ModelInspection::ClassEntry entry;
    entry.id = info.id.value;
    entry.name = info.name;
    entry.qualifiedName = info.qualifiedName;
    entry.kind = info.kind;
    entry.abstract = info.abstract;
    entry.final = info.final;
    entry.generic = info.generic;
    if (info.baseClass.has_value()) {
        entry.baseClass = info.baseClass->value;
    }
    for (const ClassId& sub : info.directSubclasses) {
        entry.directSubclasses.push_back(sub.value);
    }
    const OidInfo oid = view.oidInfo(info.id);
    if (oid.domain.has_value()) {
        entry.oidDomain = oid.domain->value;
    }
    entry.oidUuid = oid.uuid;
    entry.noOid = info.noOid;
    for (const PropertyId& propertyId : view.allProperties(info.id)) {
        const PropertyInfo property = view.propertyInfo(propertyId);
        ModelInspection::PropertyEntry propertyEntry;
        propertyEntry.id = property.id.value;
        propertyEntry.name = property.name;
        propertyEntry.kind = property.kind;
        propertyEntry.transient = property.transient;
        propertyEntry.mandatory = property.mandatory;
        propertyEntry.multiplicity = property.multiplicity;
        propertyEntry.type = property.type;
        entry.properties.push_back(std::move(propertyEntry));
    }
    return entry;
}

} // namespace

ModelInspection ModelInspection::build(const ModelView& view) {
    ModelInspection inspection;
    for (const ModelId& modelId : view.models()) {
        if (modelId.value == kImplicitBaseModel) {
            continue;  // compiler artifact, not a user model
        }
        ModelEntry modelEntry;
        modelEntry.name = modelId.value;
        modelEntry.iliVersion = view.modelVersion(modelId);

        std::map<std::string, std::size_t> topicIndex;
        for (const TopicId& topicId : view.topics(modelId)) {
            TopicEntry topic;
            topic.qualifiedName = topicId.value;
            const std::size_t dot = topicId.value.find_last_of('.');
            topic.name = dot == std::string::npos
                             ? topicId.value
                             : topicId.value.substr(dot + 1);
            topicIndex.emplace(topic.qualifiedName,
                               modelEntry.topics.size());
            modelEntry.topics.push_back(std::move(topic));
        }

        for (const ClassId& classId : view.classes()) {
            const ClassInfo info = view.classInfo(classId);
            if (info.model.value != modelEntry.name) {
                continue;
            }
            ClassEntry classEntry = buildClassEntry(view, info);
            if (info.topic.has_value()) {
                const auto topic = topicIndex.find(info.topic->value);
                if (topic != topicIndex.end()) {
                    modelEntry.topics[topic->second].classes.push_back(
                        std::move(classEntry));
                } else {
                    modelEntry.classes.push_back(std::move(classEntry));
                }
            } else {
                modelEntry.classes.push_back(std::move(classEntry));
            }
        }
        inspection.models.push_back(std::move(modelEntry));
    }
    return inspection;
}

std::string toCanonicalJson(const ModelInspection& inspection) {
    Writer writer;
    {
        ObjectScope root(writer);
        root.next();
        writer.raw("\"format\": \"ili2db-inspect-model\"");
        root.next();
        writer.raw("\"formatVersion\": 1");
        root.next();
        writer.raw("\"models\": ");
        {
            ArrayScope models(writer);
            for (const auto& model : inspection.models) {
                models.next();
                ObjectScope object(writer);
                object.next();
                writer.raw("\"name\": ");
                writer.string(model.name);
                object.next();
                writer.raw("\"iliVersion\": ");
                writer.string(model.iliVersion);
                object.next();
                writer.raw("\"topics\": ");
                {
                    ArrayScope topics(writer);
                    for (const auto& topic : model.topics) {
                        topics.next();
                        ObjectScope topicObject(writer);
                        topicObject.next();
                        writer.raw("\"name\": ");
                        writer.string(topic.name);
                        topicObject.next();
                        writer.raw("\"qualifiedName\": ");
                        writer.string(topic.qualifiedName);
                        topicObject.next();
                        writer.raw("\"classes\": ");
                        {
                            ArrayScope classes(writer);
                            for (const auto& klass : topic.classes) {
                                classes.next();
                                writeClass(writer, klass);
                            }
                        }
                    }
                }
                object.next();
                writer.raw("\"classes\": ");
                {
                    ArrayScope classes(writer);
                    for (const auto& klass : model.classes) {
                        classes.next();
                        writeClass(writer, klass);
                    }
                }
            }
        }
    }
    writer.raw("\n");
    return writer.take();
}

} // namespace model
} // namespace ili2db
