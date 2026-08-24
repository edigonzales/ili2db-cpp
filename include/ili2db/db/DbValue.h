#pragma once

// Database-neutral value types (08-class-and-api-specification.md §E.33).
//
// DbValue is the exchange type between the transfer layer and concrete
// backends. Decimal/Uuid/Date/Time/Timestamp values are transported as
// exact text (no silent precision loss, no timezone reinterpretation);
// phase 6 encoders/decoders define the canonical text forms.

#include "ili2db/core/Bytes.h"

#include <cstdint>
#include <string>
#include <variant>

namespace ili2db {
namespace db {

struct Null final {};

/// Exact decimal value as text, e.g. "123.45".
struct DecimalValue final {
    std::string text;
};

/// UUID in canonical 8-4-4-4-12 text form.
struct Uuid final {
    std::string text;
};

/// ISO 8601 date "YYYY-MM-DD".
struct DateValue final {
    std::string iso;
};

/// ISO 8601 time "HH:MM:SS" or "HH:MM:SS.ffffff".
struct TimeValue final {
    std::string iso;
};

/// ISO 8601 timestamp "YYYY-MM-DDTHH:MM:SS[.ffffff]".
struct TimestampValue final {
    std::string iso;
};

/// Geometry as stored/read by the backend: WKB/EWKB bytes plus the SRID the
/// value is stored under (05-database-backends.md §5.6).
struct GeometryDbValue final {
    Bytes bytes;
    int srid = 0;
};

using DbValue = std::variant<Null,
                             bool,
                             std::int32_t,
                             std::int64_t,
                             double,
                             DecimalValue,
                             std::string,
                             Uuid,
                             Bytes,
                             DateValue,
                             TimeValue,
                             TimestampValue,
                             GeometryDbValue>;

/// Stable family name for diagnostics, e.g. "null", "int64", "text",
/// "bytes", "geometry".
const char* dbValueName(const DbValue& value) noexcept;

} // namespace db
} // namespace ili2db
