// Phase 5 unit tests: MappingCatalog wraps the planned RelationalModel as
// the persistable runtime view (08-class-and-api-specification.md §C.28).

#include "ModelTestUtil.h"
#include "TestFramework.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/MappingPlanner.h"

#include <string>

namespace {

using ili2db::mapping::MappingCatalog;
using ili2db::mapping::MappingOptions;
using ili2db::mapping::MappingPlanner;
using ili2db::mapping::RelationalModel;
using ili2db::model::ClassId;
using ili2db::test::CompiledModel;
using ili2db::test::modelHead;

void testLookups(ili2db::test::TestContext& context) {
    CompiledModel model(
        "Cat.ili",
        modelHead("Cat", "2.3") +
            "  TOPIC T =\n"
            "    CLASS Item =\n"
            "      name : TEXT*20;\n"
            "      weight : 0.0 .. 1000.0;\n"
            "    END Item;\n"
            "  END T;\n"
            "END Cat.\n");
    if (!model.success()) {
        ++context.failures;
        return;
    }
    MappingOptions options;
    MappingPlanner planner(model.modelView(), options,
                           ili2db::mapping::postgresCapabilities());
    const RelationalModel planned = planner.plan();
    const MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(planned);

    TEST_CHECK_EQ(context, catalog.profile(),
                  std::string("ili2db-smart2-v1"));
    TEST_CHECK_EQ(context, catalog.fingerprint(), planned.fingerprint());

    const auto& byName = catalog.classByIliName("Cat.T.Item");
    TEST_CHECK_EQ(context, byName.classId.value, std::string("Cat.T.Item"));
    const auto& byId = catalog.classById(ClassId("Cat.T.Item"));
    TEST_CHECK_EQ(context, byId.classId.value, std::string("Cat.T.Item"));

    // The class owns exactly one table; the table lookup is total.
    const auto& table = catalog.table(byId.mainTable);
    TEST_CHECK_EQ(context, table.sqlName, std::string("item"));

    // Properties: T_Id/T_basket are system columns (not property mappings),
    // so the class has exactly the two scalar property mappings.
    TEST_CHECK_EQ(context, catalog.properties(byId.classId).size(), 2U);

    // Metadata plan is carried through the catalog.
    TEST_CHECK_EQ(context, catalog.metadataPlan().profile,
                  std::string("ili2db-smart2-v1"));
    TEST_CHECK_EQ(context, catalog.metadataPlan().classNames.size(), 1U);
    TEST_CHECK_EQ(context, catalog.metadataPlan().classNames[0].sqlName,
                  std::string("item"));
}

void testInheritanceProperties(ili2db::test::TestContext& context) {
    CompiledModel model(
        "Inh.ili",
        modelHead("Inh", "2.3") +
            "  TOPIC T =\n"
            "    CLASS Base =\n"
            "      baseAttr : TEXT*10;\n"
            "    END Base;\n"
            "    CLASS Sub EXTENDS Base =\n"
            "      subAttr : TEXT*10;\n"
            "    END Sub;\n"
            "  END T;\n"
            "END Inh.\n");
    MappingOptions options;
    MappingPlanner planner(model.modelView(), options,
                           ili2db::mapping::postgresCapabilities());
    const RelationalModel planned = planner.plan();
    const MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(planned);

    // Base gets its own table; Sub stores both attributes (smart2 copies
    // inherited attributes into the subclass table).
    const auto& sub = catalog.classByIliName("Inh.T.Sub");
    TEST_CHECK_EQ(context, sub.inheritance.tableChain.size(), 1U);
    TEST_CHECK_EQ(context, catalog.properties(sub.classId).size(), 2U);
}

void testUnknownLookupThrows(ili2db::test::TestContext& context) {
    CompiledModel model("Cat.ili",
                        modelHead("Cat", "2.3") +
                            "  TOPIC T =\n"
                            "    CLASS Item =\n"
                            "      name : TEXT*20;\n"
                            "    END Item;\n"
                            "  END T;\n"
                            "END Cat.\n");
    MappingOptions options;
    MappingPlanner planner(model.modelView(), options,
                           ili2db::mapping::postgresCapabilities());
    const MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(planner.plan());

    TEST_CHECK_THROWS_AS(context,
                         catalog.classByIliName("Cat.T.DoesNotExist"),
                         ili2db::Ili2dbError);
}

} // namespace

int main() {
    ili2db::test::TestContext context;
    testLookups(context);
    testInheritanceProperties(context);
    testUnknownLookupThrows(context);
    return ili2db::test::exitCode(context);
}
