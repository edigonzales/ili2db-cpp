// Example: public ili2db-cpp core API (version + typed errors).
//
// ili2db::core has no external dependencies; this example links nothing but
// the core library.

#include "ili2db/core/Error.h"
#include "ili2db/core/Version.h"

#include <cstdio>

int main() {
    std::printf("ili2db-cpp core %s\n", ili2db::version());

    try {
        throw ili2db::Ili2dbError(
            ili2db::ErrorCode::UnsupportedFeature,
            "example: feature X is not supported by profile "
            "ili2db-smart2-v1",
            [] {
                ili2db::ErrorContext context;
                context.model = std::string("ExampleModel");
                return context;
            }());
    } catch (const ili2db::Ili2dbError& error) {
        std::printf("caught: %s (%s)\n", error.what(),
                    ili2db::errorCodeName(error.code()));
        if (error.context().model) {
            std::printf("context.model: %s\n",
                        error.context().model->c_str());
        }
    }

    return 0;
}
