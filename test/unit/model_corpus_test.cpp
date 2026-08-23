// Corpus test: compiles every model in test/cases and verifies the
// ModelView semantics against the golden canonical JSON
// (06-implementation-phases.md phase 1: "Für jedes Modell wird
// inspect-model --format json kanonisch gespeichert").
//
// Golden updates are a conscious review step (AGENTS.md §3): this test only
// compares; it never regenerates goldens.

#include "ili2db/model/ModelInspection.h"
#include "ili2db/model/ModelView.h"

#include "../support/ModelTestUtil.h"
#include "../support/TestFramework.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

using namespace ili2db::model;

namespace {

std::string readFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

/// No corpus property may resolve to an unknown scalar kind (phase 1 exit
/// criterion: correct ResolvedType for every property of the corpus).
bool hasUnknownKind(const ResolvedType& type) {
    if (const auto* scalar = std::get_if<ScalarTypeInfo>(&type.value)) {
        return scalar->kind == ScalarKind::Unknown;
    }
    if (const auto* collection =
            std::get_if<CollectionTypeInfo>(&type.value)) {
        return collection->elementType != nullptr &&
               hasUnknownKind(*collection->elementType);
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    ili2db::test::TestContext context;

    const std::filesystem::path casesDir =
        argc > 1 ? argv[1] : ILI2DB_TEST_CASES_DIR;

    TEST_CHECK(context, std::filesystem::exists(casesDir));

    std::vector<std::filesystem::path> models;
    for (const auto& entry :
         std::filesystem::directory_iterator(casesDir)) {
        const std::string caseName = entry.path().filename().string();
        // Phase 1 golden cases: the 1xx series. Mapping cases (2xx) have
        // their own corpus test with mapping goldens.
        if (caseName.empty() || caseName[0] != '1') {
            continue;
        }
        const std::filesystem::path model = entry.path() / "model.ili";
        if (std::filesystem::exists(model)) {
            models.push_back(model);
        }
    }
    std::sort(models.begin(), models.end());
    TEST_CHECK(context, models.size() >= 12u);

    std::size_t checkedProperties = 0;
    for (const std::filesystem::path& model : models) {
        const std::filesystem::path caseDir = model.parent_path();
        const std::filesystem::path golden =
            caseDir / "expected-model.json";

        ili2db::test::CompiledModel compiled(model.string(),
                                             readFile(model));
        TEST_CHECK(context, compiled.success());
        if (!compiled.success()) {
            std::fprintf(stderr, "corpus model failed: %s\n",
                         model.string().c_str());
            continue;
        }

        const ModelInspection inspection =
            ModelInspection::build(compiled.modelView());

        // Exit criterion: every property has a resolved, non-unknown type.
        for (const auto& modelEntry : inspection.models) {
            const auto checkClass = [&](const auto& klass) {
                for (const auto& property : klass.properties) {
                    ++checkedProperties;
                    TEST_CHECK(context,
                               !hasUnknownKind(property.type));
                    if (hasUnknownKind(property.type)) {
                        std::fprintf(stderr,
                                     "unknown type on %s (%s)\n",
                                     property.id.c_str(),
                                     caseDir.string().c_str());
                    }
                }
            };
            for (const auto& topic : modelEntry.topics) {
                for (const auto& klass : topic.classes) {
                    checkClass(klass);
                }
            }
            for (const auto& klass : modelEntry.classes) {
                checkClass(klass);
            }
        }

        // Golden comparison.
        TEST_CHECK(context, std::filesystem::exists(golden));
        if (!std::filesystem::exists(golden)) {
            std::fprintf(stderr,
                         "missing golden file: %s\n"
                         "(generate with 'ili2pg inspect-model --model %s' "
                         "and review the output)\n",
                         golden.string().c_str(), model.string().c_str());
            continue;
        }
        const std::string actual = toCanonicalJson(inspection);
        const std::string expected = readFile(golden);
        TEST_CHECK_EQ(context, actual, expected);
    }

    TEST_CHECK(context, checkedProperties > 0u);
    std::printf("corpus: %zu models, %zu properties checked\n",
                models.size(), checkedProperties);
    return ili2db::test::exitCode(context);
}
