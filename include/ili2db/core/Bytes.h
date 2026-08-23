#pragma once

// Byte view and shared byte primitives for the local geometry codecs
// (08-class-and-api-specification.md §A.3 for Bytes; WKB helpers are
// internal to ili2db::geometry).

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ili2db {

using Bytes = std::vector<std::uint8_t>;

} // namespace ili2db
