// Corpus test: plans every 2xx phase-2 case with both backends and compares
// the canonical JSON with the reviewed goldens; negative cases (214+,
// expected-error.txt) must fail closed with the recorded error code.

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/mapping/RelationalModel.h"

#include "../support/ModelTestUtil.h"
#include "../support/TestFramework.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace ili2db::mapping;

namespace {

std::string readFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

std::string trimmed(std::string value) {
    while (!value.empty() &&
           (value.back() == '\n' || value.back() == '\r' ||
            value.back() == ' ' || value.back() == '\t')) {
        value.pop_back();
    }
    return value;
}

} // namespace

int main(int argc, char** argv) {
    ili2db::test::TestContext context;

    const std::filesystem::path casesDir =
        argc > 1 ? argv[1] : ILI2DB_TEST_CASES_DIR;

    std::vector<std::filesystem::path> cases;
    for (const auto& entry :
         std::filesystem::directory_iterator(casesDir)) {
        const std::string name = entry.path().filename().string();
        // Mapping cases: the 2xx (flat), 3xx (complex) and 4xx (geometry)
        // series.
        if (name.empty() || (name[0] != '2' && name[0] != '3' &&
                             name[0] != '4')) {
            continue;
        }
        const std::filesystem::path model = entry.path() / "model.ili";
        if (std::filesystem::exists(model)) {
            cases.push_back(entry.path());
        }
    }
    std::sort(cases.begin(), cases.end());
    TEST_CHECK(context, cases.size() >= 42u);

    std::size_t positiveCases = 0;
    for (const std::filesystem::path& caseDir : cases) {
        const std::filesystem::path modelFile = caseDir / "model.ili";
        const std::filesystem::path errorFile =
            caseDir / "expected-error.txt";

        ili2db::test::CompiledModel compiled(modelFile.string(),
                                             readFile(modelFile));
        TEST_CHECK(context, compiled.success());
        if (!compiled.success()) {
            std::fprintf(stderr, "corpus model failed to compile: %s\n",
                         modelFile.string().c_str());
            continue;
        }

        if (std::filesystem::exists(errorFile)) {
            // Negative case: planning must fail closed with the recorded
            // error code.
            const std::string expectedCode = trimmed(readFile(errorFile));
            bool threwExpected = false;
            std::string message;
            for (const BackendCapabilities& capabilities :
                 {postgresCapabilities(), geoPackageCapabilities()}) {
                MappingPlanner planner(compiled.modelView(),
                                       MappingOptions{}, capabilities);
                try {
                    (void)planner.plan();
                } catch (const ili2db::Ili2dbError& error) {
                    threwExpected =
                        threwExpected ||
                        ili2db::errorCodeName(error.code()) == expectedCode;
                    message = error.what();
                }
            }
            TEST_CHECK(context, threwExpected);
            if (!threwExpected) {
                std::fprintf(stderr,
                             "negative case %s did not fail with %s (%s)\n",
                             caseDir.string().c_str(),
                             expectedCode.c_str(), message.c_str());
            }
            continue;
        }

        // Positive case: both backends, golden byte comparison.
        ++positiveCases;
        for (const BackendCapabilities& capabilities :
             {postgresCapabilities(), geoPackageCapabilities()}) {
            const std::string suffix = capabilities.backendId == "gpkg"
                                           ? "-gpkg.json"
                                           : "-postgres.json";
            const std::filesystem::path golden =
                caseDir /
                (std::string("expected-mapping") + suffix);

            TEST_CHECK(context, std::filesystem::exists(golden));
            if (!std::filesystem::exists(golden)) {
                std::fprintf(stderr, "missing golden: %s\n",
                             golden.string().c_str());
                continue;
            }

            MappingPlanner planner(compiled.modelView(), MappingOptions{},
                                   capabilities);
            const std::string actual =
                planner.plan().canonicalJson();
            const std::string expected = readFile(golden);
            TEST_CHECK_EQ(context, actual, expected);
        }
    }

    TEST_CHECK(context, positiveCases >= 12u);
    std::printf("mapping corpus: %zu cases (%zu positive)\n", cases.size(),
                positiveCases);
    return ili2db::test::exitCode(context);
}
