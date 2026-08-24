#include "ili2db/transfer/ValueCodec.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/Column.h"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace ili2db {
namespace transfer {

namespace {

using mapping::ColumnMapping;
using mapping::LogicalColumnKind;
using mapping::ScalarMapping;

[[noreturn]] void transferError(const std::string& message) {
    throw Ili2dbError(ErrorCode::TransferError, message);
}

const ColumnMapping& columnOf(const mapping::MappingCatalog& catalog,
                              const ScalarMapping& mapping) {
    return catalog.table(mapping.table).column(mapping.column);
}

bool isUuidText(std::string_view text) {
    if (text.size() != 36) {
        return false;
    }
    const auto hex = [](char character) {
        return (character >= '0' && character <= '9') ||
               (character >= 'a' && character <= 'f') ||
               (character >= 'A' && character <= 'F');
    };
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (index == 8 || index == 13 || index == 18 || index == 23) {
            if (text[index] != '-') {
                return false;
            }
        } else if (!hex(text[index])) {
            return false;
        }
    }
    return true;
}

/// Strict padded base64 decoder (XTF BLACKBOX BINARY serialization).
Bytes decodeBase64(std::string_view text) {
    const auto value = [](char character) -> int {
        if (character >= 'A' && character <= 'Z') {
            return character - 'A';
        }
        if (character >= 'a' && character <= 'z') {
            return character - 'a' + 26;
        }
        if (character >= '0' && character <= '9') {
            return character - '0' + 52;
        }
        if (character == '+') {
            return 62;
        }
        if (character == '/') {
            return 63;
        }
        return -1;
    };

    if (text.size() % 4 != 0) {
        transferError("invalid base64 length in BLACKBOX BINARY value");
    }
    Bytes bytes;
    for (std::size_t index = 0; index < text.size(); index += 4) {
        const char c0 = text[index];
        const char c1 = text[index + 1];
        const char c2 = text[index + 2];
        const char c3 = text[index + 3];
        if (c1 == '=' || (c2 == '=' && c3 != '=')) {
            transferError("invalid base64 padding in BLACKBOX BINARY value");
        }
        const int v0 = value(c0);
        const int v1 = value(c1);
        const int v2 = c2 == '=' ? 0 : value(c2);
        const int v3 = c3 == '=' ? 0 : value(c3);
        if (v0 < 0 || v1 < 0 || v2 < 0 || v3 < 0) {
            transferError("invalid base64 character in BLACKBOX BINARY value");
        }
        const std::uint32_t combined = static_cast<std::uint32_t>(
            (v0 << 18) | (v1 << 12) | (v2 << 6) | v3);
        bytes.push_back(static_cast<std::uint8_t>((combined >> 16) & 0xff));
        if (c2 != '=') {
            bytes.push_back(static_cast<std::uint8_t>((combined >> 8) & 0xff));
        }
        if (c3 != '=') {
            bytes.push_back(static_cast<std::uint8_t>(combined & 0xff));
        }
    }
    return bytes;
}

std::string encodeBase64(const Bytes& bytes) {
    static constexpr char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    result.reserve(((bytes.size() + 2) / 3) * 4);
    for (std::size_t index = 0; index < bytes.size(); index += 3) {
        const std::uint32_t a = bytes[index];
        const std::uint32_t b =
            index + 1 < bytes.size() ? bytes[index + 1] : 0;
        const std::uint32_t c =
            index + 2 < bytes.size() ? bytes[index + 2] : 0;
        const std::uint32_t combined = (a << 16) | (b << 8) | c;
        result += alphabet[(combined >> 18) & 0x3f];
        result += alphabet[(combined >> 12) & 0x3f];
        result += index + 1 < bytes.size() ? alphabet[(combined >> 6) & 0x3f]
                                           : '=';
        result += index + 2 < bytes.size() ? alphabet[combined & 0x3f] : '=';
    }
    return result;
}

} // namespace

db::DbValue ValueCodec::decodePrimitive(
    std::string_view lexical, const ScalarMapping& mapping) const {
    return decodeColumn(lexical, columnOf(catalog_, mapping));
}

db::DbValue ValueCodec::decodeColumn(
    std::string_view lexical, const ColumnMapping& column) const {
    switch (column.logicalKind) {
    case LogicalColumnKind::Boolean:
        if (lexical == "true") {
            return db::DbValue{true};
        }
        if (lexical == "false") {
            return db::DbValue{false};
        }
        transferError("invalid boolean value: " + std::string(lexical));
    case LogicalColumnKind::Int32:
    case LogicalColumnKind::Int64: {
        std::int64_t parsed = 0;
        const auto [end, error] =
            std::from_chars(lexical.data(), lexical.data() + lexical.size(),
                            parsed);
        if (error != std::errc{} || end != lexical.data() + lexical.size()) {
            transferError("invalid integer value: " + std::string(lexical));
        }
        if (column.logicalKind == LogicalColumnKind::Int32) {
            if (parsed < std::numeric_limits<std::int32_t>::min() ||
                parsed > std::numeric_limits<std::int32_t>::max()) {
                transferError("integer value out of int32 range: " +
                              std::string(lexical));
            }
            return db::DbValue{static_cast<std::int32_t>(parsed)};
        }
        return db::DbValue{parsed};
    }
    case LogicalColumnKind::Decimal:
        // Lossless text transport (no double roundtrip).
        return db::DbValue{db::DecimalValue{std::string(lexical)}};
    case LogicalColumnKind::Double: {
        std::string text(lexical);
        errno = 0;
        char* end = nullptr;
        const double parsed = std::strtod(text.c_str(), &end);
        if (errno == ERANGE || end != text.c_str() + text.size() ||
            !std::isfinite(parsed)) {
            transferError("invalid numeric value: " + text);
        }
        return db::DbValue{parsed};
    }
    case LogicalColumnKind::String:
    case LogicalColumnKind::Xml:
        return db::DbValue{std::string(lexical)};
    case LogicalColumnKind::Uuid: {
        return db::DbValue{db::Uuid{normalizeUuid(lexical)}};
    }
    case LogicalColumnKind::Date:
        return db::DbValue{db::DateValue{std::string(lexical)}};
    case LogicalColumnKind::Time:
        return db::DbValue{db::TimeValue{std::string(lexical)}};
    case LogicalColumnKind::Timestamp:
        return db::DbValue{db::TimestampValue{std::string(lexical)}};
    case LogicalColumnKind::Binary:
        return db::DbValue{decodeBase64(lexical)};
    case LogicalColumnKind::Geometry:
        transferError("geometry values are handled by the GeometryBridge");
    }
    transferError("unsupported logical column kind in ValueCodec");
}

std::string ValueCodec::normalizeUuid(std::string_view text) {
    if (!isUuidText(text)) {
        transferError("invalid UUID value: " + std::string(text));
    }
    std::string normalized(text);
    for (char& character : normalized) {
        if (character >= 'A' && character <= 'F') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return normalized;
}

std::optional<db::DbValue> ValueCodec::decodeOptionalPrimitive(
    std::optional<std::string_view> lexical,
    const ScalarMapping& mapping) const {
    if (!lexical.has_value()) {
        return std::nullopt;
    }
    return decodePrimitive(*lexical, mapping);
}

std::string ValueCodec::encodePrimitive(
    const db::DbValue& value, const ScalarMapping& mapping) const {
    const ColumnMapping& column = columnOf(catalog_, mapping);
    return std::visit(
        [&](const auto& alternative) -> std::string {
            using T = std::decay_t<decltype(alternative)>;
            if constexpr (std::is_same_v<T, db::Null>) {
                return {};
            } else if constexpr (std::is_same_v<T, bool>) {
                return alternative ? "true" : "false";
            } else if constexpr (std::is_same_v<T, std::int32_t>) {
                return std::to_string(alternative);
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                return std::to_string(alternative);
            } else if constexpr (std::is_same_v<T, double>) {
                char buffer[64];
                std::snprintf(buffer, sizeof(buffer), "%.17g", alternative);
                return buffer;
            } else if constexpr (std::is_same_v<T, db::DecimalValue>) {
                return alternative.text;
            } else if constexpr (std::is_same_v<T, std::string>) {
                return alternative;
            } else if constexpr (std::is_same_v<T, db::Uuid>) {
                return alternative.text;
            } else if constexpr (std::is_same_v<T, Bytes>) {
                return encodeBase64(alternative);
            } else if constexpr (std::is_same_v<T, db::DateValue>) {
                return alternative.iso;
            } else if constexpr (std::is_same_v<T, db::TimeValue>) {
                return alternative.iso;
            } else if constexpr (std::is_same_v<T, db::TimestampValue>) {
                return alternative.iso;
            } else if constexpr (std::is_same_v<T, db::GeometryDbValue>) {
                transferError("geometry values are handled by the "
                              "GeometryBridge");
            }
            transferError("unsupported DbValue in ValueCodec");
        },
        value);
}

} // namespace transfer
} // namespace ili2db
