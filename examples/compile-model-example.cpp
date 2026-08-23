// Example: compile a small INTERLIS 2.3 model through ilic-fork and inspect
// it through the iox-cpp model-aware index. This is the dependency chain
// (ilic-fork + iox-cpp) that later phases build the ModelView layer on.

#include "ilic/ModelCompilation.h"
#include "iox/Events.h"
#include "iox/Version.h"
#include "iox/ilic/IlicModelIndex.h"
#include "metamodel/MetaModelStore.h"

#include <cstdio>
#include <string>
#include <utility>

namespace {

const char* kModelUri = "ExampleModel.ili";

std::string modelSource() {
    return "INTERLIS 2.3;\n"
           "\n"
           "MODEL ExampleModel (en)\n"
           "  AT \"mailto:ili2db-cpp@example.invalid\" VERSION \"2026-08-23\" =\n"
           "  TOPIC Objects =\n"
           "    CLASS Building =\n"
           "      name : TEXT*40;\n"
           "    END Building;\n"
           "  END Objects;\n"
           "END ExampleModel.\n";
}

} // namespace

int main() {
    std::printf("ilic-fork: %s\n", ilic::version());
    std::printf("iox-cpp:   %s\n", iox::version());

    ilic::ModelCompilationInput input;
    input.sources.push_back({kModelUri, modelSource(), 0});
    input.request.roots.push_back(kModelUri);

    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        std::fprintf(stderr, "example model failed to compile (%d errors)\n",
                     compilation.result().errorCount);
        return 1;
    }

    const metamodel::MetaModelStore& store = compilation.models();
    iox::ilic::IlicModelIndex index(store);

    if (index.isTopLevelTransferable(iox::IomName("Building"))) {
        const auto properties = index.transferProperties(
            iox::IomName("Building"), "ExampleModel", iox::XtfVersion::V23);
        std::printf("class Building: %zu transfer properties\n",
                    properties.size());
    }

    return 0;
}
