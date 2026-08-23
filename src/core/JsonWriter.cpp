#include "ili2db/core/JsonWriter.h"

#include <charconv>
#include <cstdio>

namespace ili2db {
namespace core {

void JsonWriter::appendEscaped(std::string_view input) {
    buffer_.reserve(buffer_.size() + input.size() + 8);
    for (const char c : input) {
        switch (c) {
        case '"':
            buffer_ += "\\\"";
            break;
        case '\\':
            buffer_ += "\\\\";
            break;
        case '\b':
            buffer_ += "\\b";
            break;
        case '\f':
            buffer_ += "\\f";
            break;
        case '\n':
            buffer_ += "\\n";
            break;
        case '\r':
            buffer_ += "\\r";
            break;
        case '\t':
            buffer_ += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char escaped[8];
                std::snprintf(escaped, sizeof(escaped), "\\u%04x",
                              static_cast<unsigned>(c));
                buffer_ += escaped;
            } else {
                buffer_ += c;
            }
            break;
        }
    }
}

void JsonWriter::number(double value) {
    char buffer[64];
    const auto [ptr, error] =
        std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (error == std::errc{}) {
        buffer_.append(buffer, ptr);
    } else {
        buffer_ += "0";
    }
}

JsonObjectScope::JsonObjectScope(JsonWriter& writer) : writer_(writer) {
    writer_.raw("{");
    ++writer_.depth_;
}

JsonObjectScope::~JsonObjectScope() {
    --writer_.depth_;
    writer_.newlineIndent();
    writer_.raw("}");
}

void JsonObjectScope::next() {
    if (!first_) {
        writer_.raw(",");
    }
    writer_.newlineIndent();
    first_ = false;
}

JsonArrayScope::JsonArrayScope(JsonWriter& writer) : writer_(writer) {
    writer_.raw("[");
    ++writer_.depth_;
}

JsonArrayScope::~JsonArrayScope() {
    --writer_.depth_;
    writer_.newlineIndent();
    writer_.raw("]");
}

void JsonArrayScope::next() {
    if (!first_) {
        writer_.raw(",");
    }
    writer_.newlineIndent();
    first_ = false;
}

} // namespace core
} // namespace ili2db
