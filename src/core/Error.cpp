#include "ili2db/core/Error.h"

#include <utility>

namespace ili2db {

const char* errorCodeName(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::InvalidArgument:
        return "InvalidArgument";
    case ErrorCode::InvalidModel:
        return "InvalidModel";
    case ErrorCode::UnsupportedFeature:
        return "UnsupportedFeature";
    case ErrorCode::UnsupportedMappingProfile:
        return "UnsupportedMappingProfile";
    case ErrorCode::MappingInvariantViolation:
        return "MappingInvariantViolation";
    case ErrorCode::MetadataMissing:
        return "MetadataMissing";
    case ErrorCode::MetadataMismatch:
        return "MetadataMismatch";
    case ErrorCode::SchemaMismatch:
        return "SchemaMismatch";
    case ErrorCode::DatabaseError:
        return "DatabaseError";
    case ErrorCode::TransferError:
        return "TransferError";
    case ErrorCode::ReferenceResolutionError:
        return "ReferenceResolutionError";
    case ErrorCode::GeometryError:
        return "GeometryError";
    }
    return "Unknown";
}

Ili2dbError::Ili2dbError(ErrorCode code, std::string message,
                         ErrorContext context)
    : std::runtime_error(std::move(message)),
      code_(code),
      context_(std::move(context)) {}

} // namespace ili2db
