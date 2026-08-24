// Phase 5 golden test: PostgresDialect::renderCreate output for selected
// corpus cases must match the reviewed expected-ddl-postgres.sql goldens
// byte for byte (02-architecture.md §14: stable DDL order).

#include "TestFramework.h"

#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/postgres/PostgresDialect.h"
#include "ili2db/schema/SchemaLowerer.h"

#include "ilic/ModelCompilation.h"
#include "ili2db/model/ModelView.h"

#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#ifndef ILI2DB_TEST_CASES_DIR
#error "ILI2DB_TEST_CASES_DIR is required"
#endif

namespace {

using ili2db::mapping::MappingOptions;
using ili2db::mapping::MappingPlanner;
using ili2db::schema::Backend;
using ili2db::schema::SchemaLowerer;

std::string readFile(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

/// Renders the postgres DDL for one corpus case; crs "AUTHORITY:code" is
/// applied as --default-crs when given.
std::string renderDdl(const std::string& caseDir,
                      const std::string& defaultCrs) {
    ilic::ModelCompilationInput input;
    const std::string path = caseDir + "/model.ili";
    std::string content = readFile(path);
    input.sources.push_back({path, std::move(content), 0});
    input.request.roots.push_back(path);
    ilic::ModelCompilation compilation(std::move(input));
    if (!compilation.success()) {
        return std::string("COMPILATION FAILED\n");
    }

    const ili2db::model::ModelView view(compilation.models());
    MappingOptions options;
    if (!defaultCrs.empty()) {
        const std::size_t colon = defaultCrs.find(':');
        options.defaultCrs = ili2db::mapping::CrsBinding{
            defaultCrs.substr(0, colon),
            std::atoi(defaultCrs.substr(colon + 1).c_str()), {}};
    }
    MappingPlanner planner(view, options,
                           ili2db::mapping::postgresCapabilities());
    const ili2db::mapping::RelationalModel model = planner.plan();

    const SchemaLowerer lowerer(Backend::Postgres);
    const ili2db::schema::Schema schema = lowerer.lower(model);
    const ili2db::postgres::PostgresDialect dialect;
    std::string ddl;
    for (const ili2db::schema::SqlStatement& statement :
         dialect.renderCreate(schema)) {
        ddl += statement.sql;
        ddl += ";\n";
    }
    return ddl;
}

int checkCase(ili2db::test::TestContext& context,
              const std::string& caseName, const std::string& defaultCrs) {
    const std::string caseDir =
        std::string(ILI2DB_TEST_CASES_DIR) + "/" + caseName;
    const std::string goldenPath = caseDir + "/expected-ddl-postgres.sql";

    const std::string actual = renderDdl(caseDir, defaultCrs);
    ++context.checks;

    // Deliberate developer mode for golden regeneration; goldens must only
    // be updated after fachliche review (AGENTS.md: no silent overwrites).
    if (std::getenv("ILI2DB_DDL_GOLDEN_UPDATE") != nullptr) {
        std::ofstream output(goldenPath, std::ios::binary);
        output << actual;
        std::printf("wrote %s\n", goldenPath.c_str());
        return 0;
    }

    const std::string expected = readFile(goldenPath);
    if (actual != expected) {
        std::fprintf(stderr,
                     "FAIL ddl golden %s: output differs from %s\n",
                     caseName.c_str(), goldenPath.c_str());
        ++context.failures;
    }
    return context.failures;
}

} // namespace

int main() {
    ili2db::test::TestContext context;
    checkCase(context, "100_scalar_basics", "");
    checkCase(context, "300_inheritance_abstract_base", "");
    checkCase(context, "109_geometry", "EPSG:21781");
    return ili2db::test::exitCode(context);
}
