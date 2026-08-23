// Installed-package consumer probe: uses the public ili2db-cpp API and, via
// the transitive link interface of ili2db::model, the ilic-fork API.

#include "ili2db/core/Error.h"
#include "ili2db/core/Version.h"

#include "ilic/Compiler.h"

#include <cstdio>
#include <string>

int main() {
    const char* ili2dbVersion = ili2db::version();
    if (ili2dbVersion == nullptr || ili2dbVersion[0] == '\0') {
        std::fprintf(stderr, "consumer: empty ili2db version\n");
        return 1;
    }

    ili2db::Ili2dbError error(ili2db::ErrorCode::UnsupportedFeature,
                              "consumer probe");
    if (error.code() != ili2db::ErrorCode::UnsupportedFeature) {
        std::fprintf(stderr, "consumer: error code mismatch\n");
        return 1;
    }

    // Transitive dependency through ili2db::model -> ilic::core.
    const char* ilicVersion = ilic::version();
    if (ilicVersion == nullptr || ilicVersion[0] == '\0') {
        std::fprintf(stderr, "consumer: empty ilic version\n");
        return 1;
    }

    std::printf("consumer ok: ili2db %s, ilic %s\n", ili2dbVersion,
                ilicVersion);
    return 0;
}
