// Phase 0 dependency canary: ilic-fork compiler.
//
// Compiles a tiny INTERLIS 2.3 model through ilic::ModelCompilation and
// verifies the runtime version contract against the configure-time recorded
// version (11-source-baseline.md §6: run the canaries against the actual
// dependency state).

#include "ilic/Compiler.h"
#include "ilic/ModelCompilation.h"
#include "metamodel/MetaModelStore.h"
#include "metamodel/SemanticChecker.h"

#include "ili2db/core/DependencyInfo.h"

#include "../support/CanaryModel.h"
#include "../support/TestFramework.h"

#include <string>
#include <utility>

int main() {
    ili2db::test::TestContext context;

    // Runtime version contract: the linked library must report the version
    // family recorded at configure time ("0.10.0-SNAPSHOT" vs "0.10.0").
    TEST_CHECK(context, ilic::version() != nullptr);
    if (ilic::version() != nullptr) {
        const std::string runtime(ilic::version());
        const std::string recorded(ili2db::DependencyInfo::ilicVersion);
        TEST_CHECK(context, !runtime.empty());
        TEST_CHECK(context, runtime.rfind(recorded, 0) == 0);
    }

    // Positive canary: minimal model compiles and lands in the store.
    {
        ilic::ModelCompilationInput input;
        input.sources.push_back({ili2db::test::canaryModelUri(),
                                 ili2db::test::canaryModelSource(), 0});
        input.request.roots.push_back(ili2db::test::canaryModelUri());

        ilic::ModelCompilation compilation(std::move(input));

        TEST_CHECK(context, compilation.success());
        TEST_CHECK(context, compilation.result().errorCount == 0);
        TEST_CHECK(context, compilation.sourceUris().size() == 1u);

        // models() throws std::logic_error on an unsuccessful compilation;
        // only access the store when the compilation succeeded.
        if (compilation.success()) {
            const metamodel::MetaModelStore& store = compilation.models();
            // The store always contains the implicit INTERLIS base model
            // first; find CanaryModel by name.
            const metamodel::Model* canaryModel = nullptr;
            for (const metamodel::Model* model : store.models()) {
                if (model->Name == "CanaryModel") {
                    canaryModel = model;
                }
            }
            TEST_CHECK(context, canaryModel != nullptr);
            if (canaryModel != nullptr) {
                TEST_CHECK_EQ(context, canaryModel->iliVersion,
                              std::string("2.3"));
            }

            bool foundThing = false;
            for (const metamodel::Type* type : store.types()) {
                const auto* cls = dynamic_cast<const metamodel::Class*>(type);
                if (cls != nullptr &&
                    cls->Kind == metamodel::Class::ClassVal &&
                    cls->Name == "Thing") {
                    foundThing = true;
                    // ilic-side multiplicity contract (INTERLIS 2):
                    // MANDATORY -> 1..1, plain attribute -> 0..1.
                    for (const metamodel::AttrOrParam* attr :
                         cls->ClassAttribute) {
                        const auto cardinality =
                            metamodel::attributeCardinality(
                                const_cast<metamodel::Type*>(attr->Type));
                        if (attr->Name == "id") {
                            TEST_CHECK(context, cardinality.Min == 1);
                            TEST_CHECK(context, cardinality.Max == 1);
                        } else if (attr->Name == "name") {
                            TEST_CHECK(context, cardinality.Min == 0);
                            TEST_CHECK(context, cardinality.Max == 1);
                        }
                    }
                }
            }
            TEST_CHECK(context, foundThing);
        }
    }

    // Negative canary: invalid source reports failure instead of throwing.
    {
        ilic::ModelCompilationInput input;
        input.sources.push_back(
            {"Broken.ili", "this is not interlis", 0});
        input.request.roots.push_back("Broken.ili");

        ilic::ModelCompilation compilation(std::move(input));

        TEST_CHECK(context, !compilation.success());
        TEST_CHECK(context, compilation.result().errorCount > 0);
    }

    return ili2db::test::exitCode(context);
}
