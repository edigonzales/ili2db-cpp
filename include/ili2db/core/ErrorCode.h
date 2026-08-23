#pragma once

// Error taxonomy for ili2db-cpp (08-class-and-api-specification.md §A.2).
//
// Typed errors carry context; callers and CLIs can react without parsing
// message text.

namespace ili2db {

enum class ErrorCode {
    InvalidArgument,
    InvalidModel,
    UnsupportedFeature,
    UnsupportedMappingProfile,
    MappingInvariantViolation,
    MetadataMissing,
    MetadataMismatch,
    SchemaMismatch,
    DatabaseError,
    TransferError,
    ReferenceResolutionError,
    GeometryError
};

/// Stable, human-readable name of an ErrorCode (for diagnostics/logs).
const char* errorCodeName(ErrorCode code) noexcept;

} // namespace ili2db
