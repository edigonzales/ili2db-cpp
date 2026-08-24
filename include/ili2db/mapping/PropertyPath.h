#pragma once

// PropertyPath: stable, serializable path into nested model structure
// (08-class-and-api-specification.md §C.14, 01-upstream-analysis.md §5).
//
// Path identity is based on stable property IDs/FQNs, never on pointer
// equality. Flat scalar mappings use a single Property segment; structure
// nesting, collection elements and type discriminators extend the path in
// later phases.

#include "ili2db/model/Ids.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ili2db {
namespace mapping {

enum class PathSegmentKind {
    Property,
    Element,
    TypeDiscriminator
};

struct PropertyPathSegment final {
    PathSegmentKind kind = PathSegmentKind::Property;
    model::PropertyId property;
    std::optional<std::uint32_t> index;
};

struct PropertyPath final {
    std::vector<PropertyPathSegment> segments;

    /// Canonical, stable serialization key, e.g. "p:Model.Topic.Class.attr"
    /// or "p:Model.Topic.Class.list:e:p:Model.Topic.Class.attr".
    std::string canonicalKey() const;

    friend bool operator==(const PropertyPath& left,
                           const PropertyPath& right) {
        if (left.segments.size() != right.segments.size()) {
            return false;
        }
        for (std::size_t index = 0; index < left.segments.size(); ++index) {
            const PropertyPathSegment& a = left.segments[index];
            const PropertyPathSegment& b = right.segments[index];
            if (a.kind != b.kind || a.property != b.property ||
                a.index != b.index) {
                return false;
            }
        }
        return true;
    }
    friend bool operator!=(const PropertyPath& left,
                           const PropertyPath& right) {
        return !(left == right);
    }
};

} // namespace mapping
} // namespace ili2db
