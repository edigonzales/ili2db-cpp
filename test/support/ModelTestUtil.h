#pragma once

// Helper for ModelView unit tests: compiles an in-memory ILI model and
// keeps the store alive while the view exists (02-architecture.md §4.1).

#include "ilic/ModelCompilation.h"
#include "ili2db/model/ModelView.h"

#include <string>
#include <utility>

namespace ili2db {
namespace test {

struct CompiledModel final {
    explicit CompiledModel(std::string uri, std::string source)
        : compilation(makeCompilation(std::move(uri), std::move(source))) {
        if (compilation.success()) {
            view = std::make_unique<model::ModelView>(compilation.models());
        }
    }

    static ilic::ModelCompilation makeCompilation(std::string uri,
                                                  std::string source) {
        ilic::ModelCompilationInput input;
        input.sources.push_back({uri, std::move(source), 0});
        input.request.roots.push_back(uri);
        return ilic::ModelCompilation(std::move(input));
    }

    bool success() const { return compilation.success(); }

    const model::ModelView& modelView() const { return *view; }

    ilic::ModelCompilation compilation;
    std::unique_ptr<model::ModelView> view;
};

inline std::string modelHead(const char* name, const char* version) {
    std::string out = "INTERLIS ";
    out += version;
    out += ";\n\nMODEL ";
    out += name;
    out += " (en) AT \"mailto:ili2db-cpp@example.invalid\" VERSION "
           "\"2026-08-23\" =\n";
    return out;
}

} // namespace test
} // namespace ili2db
