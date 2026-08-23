#include "ili2db/mapping/PropertyPath.h"

#include <string>

namespace ili2db {
namespace mapping {

std::string PropertyPath::canonicalKey() const {
    std::string key;
    for (const PropertyPathSegment& segment : segments) {
        switch (segment.kind) {
        case PathSegmentKind::Property:
            key += "p:";
            key += segment.property.value;
            break;
        case PathSegmentKind::Element:
            key += ":e";
            if (segment.index.has_value()) {
                key += std::to_string(*segment.index);
            }
            break;
        case PathSegmentKind::TypeDiscriminator:
            key += ":t";
            break;
        }
    }
    return key;
}

} // namespace mapping
} // namespace ili2db
