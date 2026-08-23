#pragma once

// Minimal deterministic JSON writer for canonical test/CLI output.
//
// Deliberately dependency-free (00-scope-and-principles.md §7: no framework
// for small helpers). Output is deterministic for equal input sequences:
// no map iteration order, no float formatting locale dependence
// (std::to_chars shortest round-trip for doubles).

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace ili2db {
namespace core {

class JsonWriter final {
public:
    /// Returns the accumulated JSON and resets the writer.
    std::string take() { return std::move(buffer_); }

    void newlineIndent() {
        buffer_ += '\n';
        buffer_.append(static_cast<std::size_t>(depth_) * 2, ' ');
    }

    void raw(std::string_view value) { buffer_ += value; }
    void string(std::string_view value) {
        buffer_ += '"';
        appendEscaped(value);
        buffer_ += '"';
    }
    void null() { buffer_ += "null"; }
    void boolean(bool value) { buffer_ += value ? "true" : "false"; }

    void number(std::uint64_t value) { buffer_ += std::to_string(value); }
    void numberSigned(std::int64_t value) {
        buffer_ += std::to_string(value);
    }

    void number(double value);

    int depth_ = 0;

private:
    void appendEscaped(std::string_view input);
    std::string buffer_;
};

/// RAII scope helpers: opening writes '{'/'[' and increases the indent,
/// closing (in the destructor) decreases the indent and writes the closing
/// bracket on its own line. next() separates entries with ','.
class JsonObjectScope final {
public:
    explicit JsonObjectScope(JsonWriter& writer);
    ~JsonObjectScope();
    void next();

private:
    JsonWriter& writer_;
    bool first_ = true;
};

class JsonArrayScope final {
public:
    explicit JsonArrayScope(JsonWriter& writer);
    ~JsonArrayScope();
    void next();

private:
    JsonWriter& writer_;
    bool first_ = true;
};

} // namespace core
} // namespace ili2db
