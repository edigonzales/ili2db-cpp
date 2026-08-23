// ili2db — optional unified developer frontend (02-architecture.md §12 MAY).
//
// Thin main over ili2db::CliApplication. This is not a replacement for the
// user-facing ili2pg/ili2gpkg executables.

#include "ili2db/cli/CliApplication.h"

#include "ili2db/core/Error.h"

#include <cstdio>
#include <exception>

int main(int argc, char** argv) {
    ili2db::CliApplication app(ili2db::BackendKind::None);
    try {
        return app.run(argc, argv);
    } catch (const ili2db::Ili2dbError& error) {
        std::fprintf(stderr, "error: %s (%s)\n", error.what(),
                     ili2db::errorCodeName(error.code()));
        if (error.context().table) {
            std::fprintf(stderr, "  table: %s\n",
                         error.context().table->c_str());
        }
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        return 1;
    }
}
