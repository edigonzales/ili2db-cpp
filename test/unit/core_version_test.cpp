// Unit test: version contract of ili2db-core.
//
// The generated public header and the runtime function must agree, and the
// recorded dependency info must be present (configure-time values; the
// runtime side of the dependency version contract is checked by the canary
// tests).

#include "ili2db/core/DependencyInfo.h"
#include "ili2db/core/Version.h"

#include "../support/TestFramework.h"

#include <cstring>
#include <string>

int main() {
    ili2db::test::TestContext context;

    const char* runtime = ili2db::version();
    TEST_CHECK(context, runtime != nullptr);
    if (runtime != nullptr) {
        const std::string runtimeStr(runtime);
        TEST_CHECK_EQ(context, runtimeStr, std::string(ILI2DB_VERSION_STRING));

        // "x.y.z" shape: digits separated by single dots.
        bool shapeOk = !runtimeStr.empty() && runtimeStr.find('.') !=
                                                   std::string::npos;
        bool expectDigit = true;
        for (char c : runtimeStr) {
            if (expectDigit) {
                shapeOk = shapeOk && (c >= '0' && c <= '9');
                expectDigit = false;
            } else if (c == '.') {
                expectDigit = true;
            } else if (c >= '0' && c <= '9') {
                shapeOk = false;
            } else {
                shapeOk = false;
            }
        }
        shapeOk = shapeOk && !expectDigit;
        TEST_CHECK(context, shapeOk);
    }

    TEST_CHECK(context, std::strlen(ILI2DB_VERSION_STRING) > 0);
    static_assert(ILI2DB_VERSION_MAJOR >= 0,
                  "ILI2DB_VERSION_MAJOR must be non-negative");
    static_assert(ILI2DB_VERSION_MINOR >= 0,
                  "ILI2DB_VERSION_MINOR must be non-negative");
    static_assert(ILI2DB_VERSION_PATCH >= 0,
                  "ILI2DB_VERSION_PATCH must be non-negative");

    TEST_CHECK(context, std::strlen(ili2db::DependencyInfo::ilicVersion) > 0);
    TEST_CHECK(context, std::strlen(ili2db::DependencyInfo::ioxVersion) > 0);
    TEST_CHECK(context,
               std::strlen(ili2db::DependencyInfo::resolutionMode) > 0);
    TEST_CHECK(context,
               std::strlen(ili2db::DependencyInfo::ilicBaseline) == 40u);
    TEST_CHECK(context, std::strlen(ili2db::DependencyInfo::ioxBaseline) == 40u);

    const char* ilicCommit = ili2db::DependencyInfo::ilicCommit;
    const char* ioxCommit = ili2db::DependencyInfo::ioxCommit;
    if (std::strlen(ilicCommit) > 0) {
        TEST_CHECK(context, std::strlen(ilicCommit) >= 7);
    }
    if (std::strlen(ioxCommit) > 0) {
        TEST_CHECK(context, std::strlen(ioxCommit) >= 7);
    }

    return ili2db::test::exitCode(context);
}
