#include "PlannerState.h"

#include "ili2db/core/Error.h"

#include <utility>

namespace ili2db {
namespace mapping {

void throwUnsupported(const model::ClassInfo& classInfo,
                      const model::PropertyInfo* property,
                      const std::string& feature,
                      const std::string& planned) {
    ErrorContext context;
    context.model = classInfo.model.value;
    context.classFqn = classInfo.qualifiedName;
    if (property != nullptr) {
        context.propertyFqn = property->qualifiedName;
    }
    const std::string subject =
        property != nullptr ? property->qualifiedName : classInfo.qualifiedName;
    throw Ili2dbError(
        ErrorCode::UnsupportedFeature,
        subject + " uses " + feature + "; profile " + kSupportedProfile +
            " does not support it (" + planned + ")",
        std::move(context));
}

std::string propertyMappingIdValue(const std::string& propertyFqn,
                                   const std::string& tableId) {
    return propertyFqn + "@" + tableId;
}

std::string columnIdValue(const std::string& tableId,
                          const std::string& sqlName) {
    return tableId + "." + sqlName;
}

} // namespace mapping
} // namespace ili2db
