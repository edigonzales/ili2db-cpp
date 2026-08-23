#pragma once

#include "ili2db/core/ErrorCode.h"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace ili2db {

/// Optional fachlicher Kontext eines Fehlers (AGENTS.md §13): model, topic,
/// class, property, basket, TID, table, column sowie Transfer-SourceLocation.
struct ErrorContext final {
    std::optional<std::string> model;
    std::optional<std::string> topic;
    std::optional<std::string> classFqn;
    std::optional<std::string> propertyFqn;
    std::optional<std::string> basketId;
    std::optional<std::string> iliTid;
    std::optional<std::string> table;
    std::optional<std::string> column;
    std::optional<std::string> source;
    std::optional<std::uint64_t> line;
    std::optional<std::uint64_t> columnNumber;
};

/// Typed error used across all ili2db-cpp layers.
///
/// Do not report fachliche Fehler via assert; asserts are reserved for
/// programming invariants (08-class-and-api-specification.md §A.2).
class Ili2dbError final : public std::runtime_error {
public:
    Ili2dbError(ErrorCode code, std::string message,
                ErrorContext context = {});

    ErrorCode code() const noexcept { return code_; }
    const ErrorContext& context() const noexcept { return context_; }

private:
    ErrorCode code_;
    ErrorContext context_;
};

} // namespace ili2db
