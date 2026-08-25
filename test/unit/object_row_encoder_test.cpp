// Phase 6b unit tests: ObjectRowEncoder plans row mutations for flat
// scalar objects (pure, no database); PostgresDialect::renderInsert builds
// the parameterized INSERT with stable column order.

#include "ModelTestUtil.h"
#include "TestFramework.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/transfer/GeometryBridge.h"
#include "ili2db/transfer/IdGenerator.h"
#include "ili2db/transfer/ObjectRowEncoder.h"
#include "ili2db/transfer/ValueCodec.h"

#include "iox/IomObject.h"
#include "iox/IomName.h"

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#if ILI2DB_HAS_POSTGRES
#include "ili2db/postgres/PostgresDialect.h"
#include "ili2db/postgres/PostgisGeometryBinder.h"
#endif

namespace {

using ili2db::db::DbValue;
using ili2db::mapping::MappingCatalog;
using ili2db::mapping::MappingOptions;
using ili2db::mapping::MappingPlanner;
using ili2db::mapping::RelationalModel;
using ili2db::mapping::TableId;
using ili2db::test::CompiledModel;
using ili2db::test::modelHead;
using ili2db::transfer::GeometryBridge;
using ili2db::transfer::IdGenerator;
using ili2db::transfer::ImportContext;
using ili2db::transfer::ObjectIdentity;
using ili2db::transfer::ObjectRowEncoder;
using ili2db::transfer::ValueCodec;

#if ILI2DB_HAS_POSTGRES
using TestGeometryBinder = ili2db::postgres::PostgisGeometryBinder;
#else
class TestGeometryBinder final : public ili2db::transfer::GeometryValueBinder {
public:
    ili2db::db::DbValue bind(
        const ili2db::transfer::GeometryValue& geometry) const override {
        return ili2db::db::DbValue{
            ili2db::db::GeometryDbValue{geometry.wkb, geometry.srid}};
    }
};
#endif

/// Test-only deterministic id source.
class TestIdGenerator final : public IdGenerator {
public:
    std::int64_t nextId() override { return ++counter_; }

private:
    std::int64_t counter_ = 100;
};

void testFlatEncoding(ili2db::test::TestContext& context) {
    CompiledModel model(
        "Flat.ili",
        modelHead("Flat", "2.3") +
            "  TOPIC Objects =\n"
            "    CLASS Sample =\n"
            "      flag : BOOLEAN;\n"
            "      count : 0 .. 2147483647;\n"
            "      label : TEXT*40;\n"
            "    END Sample;\n"
            "  END Objects;\n"
            "END Flat.\n");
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
    const ValueCodec codec(catalog);
    GeometryBridge bridge;
    ili2db::transfer::IdentityMap identities;
    ili2db::transfer::DeferredReferenceQueue deferred;
    TestGeometryBinder geometryBinder;
    TestIdGenerator idGenerator;
    const ObjectRowEncoder encoder(catalog, codec, bridge, geometryBinder,
                                   idGenerator, identities, deferred);

    iox::IomObject object(iox::IomName("Flat.Objects.Sample"),
                          std::string("tid-1"));
    object.setPrimitive(iox::IomName("flag"), "true");
    object.setPrimitive(iox::IomName("count"), "42");
    object.setPrimitive(iox::IomName("label"), "hello");

    ObjectIdentity identity;
    identity.sqlId = 7;
    identity.concreteClass =
        ili2db::model::ClassId("Flat.Objects.Sample");
    identity.basketSqlId = 3;
    ImportContext importContext;
    importContext.basketSqlId = 3;
    importContext.basketId = "b1";
    importContext.topic = "Flat.Objects";

    const std::vector<ili2db::transfer::RowMutation> mutations =
        encoder.encodeTopLevel(object, identity, importContext);
    TEST_CHECK_EQ(context, mutations.size(), 1U);
    if (mutations.size() != 1U) {
        return;
    }

    const auto& mutation = mutations[0];
    TEST_CHECK(context, mutation.table == TableId("Flat.Objects.Sample"));

    // Values follow the table column order (04 §9: t_id, t_basket, ...).
    const auto& columns = catalog.table(mutation.table).columns;
    TEST_CHECK_EQ(context, mutation.values.size(), columns.size());

    const auto valueOf = [&](std::size_t index) -> const DbValue& {
        return mutation.values[index].second;
    };
    TEST_CHECK(context,
               std::get<std::int64_t>(valueOf(0)) == 7);
    TEST_CHECK(context,
               std::get<std::int64_t>(valueOf(1)) == 3);
    // Property columns in mapping order: flag, count, label.
    const std::string& column0 = columns[2].sqlName;
    (void)column0;
    TEST_CHECK(context, std::get<bool>(valueOf(2)));
    TEST_CHECK_EQ(context,
                  std::get<std::int32_t>(valueOf(3)),
                  static_cast<std::int32_t>(42));
    TEST_CHECK_EQ(context, std::get<std::string>(valueOf(4)),
                  std::string("hello"));
}

void testMissingPropertyBindsNull(ili2db::test::TestContext& context) {
    CompiledModel model(
        "Flat.ili",
        modelHead("Flat", "2.3") +
            "  TOPIC Objects =\n"
            "    CLASS Sample =\n"
            "      label : TEXT*40;\n"
            "    END Sample;\n"
            "  END Objects;\n"
            "END Flat.\n");
    MappingOptions options;
    MappingPlanner planner(model.modelView(), options,
                           ili2db::mapping::postgresCapabilities());
    const RelationalModel planned = planner.plan();
    const MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(planned);
    const ValueCodec codec(catalog);
    GeometryBridge bridge;
    ili2db::transfer::IdentityMap identities;
    ili2db::transfer::DeferredReferenceQueue deferred;
    TestGeometryBinder geometryBinder;
    TestIdGenerator idGenerator;
    const ObjectRowEncoder encoder(catalog, codec, bridge, geometryBinder,
                                   idGenerator, identities, deferred);

    iox::IomObject object(iox::IomName("Flat.Objects.Sample"),
                          std::string("tid-2"));
    ObjectIdentity identity;
    identity.sqlId = 8;
    identity.concreteClass = ili2db::model::ClassId("Flat.Objects.Sample");
    ImportContext importContext;
    const auto mutations =
        encoder.encodeTopLevel(object, identity, importContext);
    TEST_CHECK_EQ(context, mutations.size(), 1U);
    if (mutations.size() == 1U) {
        const auto& mutation = mutations[0];
        // Third column is "label" (after t_id/t_basket); missing property
        // binds NULL, never an empty string (08 §G.42).
        TEST_CHECK(context,
                   std::holds_alternative<ili2db::db::Null>(
                       mutation.values[2].second));
    }
}

#if ILI2DB_HAS_POSTGRES
void testRenderInsert(ili2db::test::TestContext& context) {
    CompiledModel model(
        "Flat.ili",
        modelHead("Flat", "2.3") +
            "  TOPIC Objects =\n"
            "    CLASS Sample =\n"
            "      flag : BOOLEAN;\n"
            "      label : TEXT*40;\n"
            "    END Sample;\n"
            "  END Objects;\n"
            "END Flat.\n");
    MappingOptions options;
    MappingPlanner planner(model.modelView(), options,
                           ili2db::mapping::postgresCapabilities());
    const RelationalModel planned = planner.plan();
    const MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(planned);
    const ili2db::postgres::PostgresDialect dialect;

    const std::string sql = dialect.renderInsert(planned.tables()[0]);
    TEST_CHECK_EQ(context, sql,
                  std::string("INSERT INTO \"sample\" (\"t_id\", "
                              "\"t_basket\", \"flag\", \"label\") VALUES "
                              "($1, $2, $3, $4)"));
}
#endif

} // namespace

int main() {
    ili2db::test::TestContext context;
    testFlatEncoding(context);
    testMissingPropertyBindsNull(context);
#if ILI2DB_HAS_POSTGRES
    testRenderInsert(context);
#endif
    return ili2db::test::exitCode(context);
}
