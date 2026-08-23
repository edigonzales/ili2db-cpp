// Phase 0 dependency canary: iox-cpp model-aware adapter.
//
// Builds iox::ilic::IlicModelIndex over the compiled metamodel store and
// performs minimal transfer lookups. No transfer (XTF) I/O happens here —
// that is phase 6+ work; this only proves the dependency link chain
// ilic::core -> iox::ilic works and records the baseline transfer semantics.

#include "ilic/ModelCompilation.h"
#include "iox/Events.h"
#include "iox/Version.h"
#include "iox/ilic/IlicModelIndex.h"
#include "metamodel/MetaModelStore.h"

#include "ili2db/core/DependencyInfo.h"

#include "../support/CanaryModel.h"
#include "../support/TestFramework.h"

#include <string>
#include <utility>

int main() {
    ili2db::test::TestContext context;

    // Runtime version contract of iox-cpp.
    TEST_CHECK(context, iox::version() != nullptr);
    if (iox::version() != nullptr) {
        const std::string runtime(iox::version());
        const std::string recorded(ili2db::DependencyInfo::ioxVersion);
        TEST_CHECK(context, !runtime.empty());
        TEST_CHECK(context, runtime.rfind(recorded, 0) == 0);
    }

    ilic::ModelCompilationInput input;
    input.sources.push_back({ili2db::test::canaryModelUri(),
                             ili2db::test::canaryModelSource(), 0});
    input.request.roots.push_back(ili2db::test::canaryModelUri());

    ilic::ModelCompilation compilation(std::move(input));
    TEST_CHECK(context, compilation.success());
    if (!compilation.success()) {
        return ili2db::test::exitCode(context);
    }

    const metamodel::MetaModelStore& store = compilation.models();

    // The index is a compact value index; the store may be destroyed right
    // after construction (documented iox::ilic contract).
    iox::ilic::IlicModelIndex index(store);

    TEST_CHECK(context, index.isTopLevelTransferable(iox::IomName("Thing")));

    // resolveClass returns the canonical fully qualified name.
    const auto resolvedClass = index.resolveClass(
        iox::IomName("Thing"), "CanaryModel", iox::XtfVersion::V23);
    TEST_CHECK(context, resolvedClass.has_value());
    if (resolvedClass.has_value()) {
        TEST_CHECK_EQ(context, resolvedClass->interlisName(),
                      std::string("CanaryModel.Objects.Thing"));
    }

    // Transfer properties in declaration order.
    const auto properties = index.transferProperties(
        iox::IomName("Thing"), "CanaryModel", iox::XtfVersion::V23);
    TEST_CHECK(context, properties.size() == 2u);
    if (properties.size() == 2u) {
        TEST_CHECK_EQ(context, properties[0].interlisName(),
                      std::string("id"));
        TEST_CHECK_EQ(context, properties[1].interlisName(),
                      std::string("name"));
    }

    // INTERLIS 2 attribute multiplicity semantics at the pinned baseline:
    // "MANDATORY TEXT*10" -> 1..1, plain "TEXT*40" -> 0..1 (optional).
    const auto mandatoryId = index.propertyDescriptor(
        iox::IomName("Thing"), iox::IomName("id"), "CanaryModel",
        iox::XtfVersion::V23);
    TEST_CHECK(context, mandatoryId.has_value());
    if (mandatoryId.has_value()) {
        TEST_CHECK(context,
                   mandatoryId->kind == iox::ilic::PropertyKind::Attribute);
        TEST_CHECK(context,
                   mandatoryId->valueKind ==
                       iox::ilic::PropertyValueKind::String);
        TEST_CHECK(context, mandatoryId->mandatory);
        TEST_CHECK(context, mandatoryId->cardinalityMin == 1);
        TEST_CHECK(context, mandatoryId->cardinalityMax &&
                               *mandatoryId->cardinalityMax == 1);
    }

    const auto optionalName = index.propertyDescriptor(
        iox::IomName("Thing"), iox::IomName("name"), "CanaryModel",
        iox::XtfVersion::V23);
    TEST_CHECK(context, optionalName.has_value());
    if (optionalName.has_value()) {
        TEST_CHECK(context,
                   optionalName->kind == iox::ilic::PropertyKind::Attribute);
        TEST_CHECK(context,
                   optionalName->valueKind ==
                       iox::ilic::PropertyValueKind::String);
        TEST_CHECK(context, !optionalName->mandatory);
        TEST_CHECK(context, optionalName->cardinalityMin == 0);
        TEST_CHECK(context, optionalName->cardinalityMax &&
                               *optionalName->cardinalityMax == 1);
    }

    return ili2db::test::exitCode(context);
}
