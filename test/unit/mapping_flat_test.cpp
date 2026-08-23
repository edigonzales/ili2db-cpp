// Unit test: flat scalar mapping semantics and determinism
// (06-implementation-phases.md phase 2).
//
// Covers system columns, logical type mapping, enum-as-text, OID handling,
// naming, the 100x determinism requirement and the fingerprint contract.

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/mapping/RelationalModel.h"

#include "../support/ModelTestUtil.h"
#include "../support/TestFramework.h"

#include <string>
#include <variant>

using namespace ili2db;
using namespace ili2db::mapping;

namespace {

const std::string kFlatModel =
    ili2db::test::modelHead("FlatModel", "2.3") +
    R"(
  DOMAIN
    Color = (red, green, blue);

  TOPIC Objects =
    OID AS INTERLIS.STANDARDOID;
    CLASS Sample =
      id : MANDATORY TEXT*10;
      count : 0 .. 2147483647;
      big : -9223372036854775808 .. 9223372036854775807;
      ratio : 0.0 .. 9999.99;
      color : Color;
      flag : BOOLEAN;
    END Sample;
  END Objects;
END FlatModel.
)";

const std::string kUuidModel =
    ili2db::test::modelHead("UuidModel", "2.3") +
    R"(
  TOPIC Objects =
    OID AS INTERLIS.UUIDOID;
    CLASS Sample =
      name : TEXT*20;
    END Sample;
  END Objects;
END UuidModel.
)";

const std::string kNoOidModel =
    ili2db::test::modelHead("NoOidModel", "2.3") +
    R"(
  TOPIC Objects =
    CLASS Sample =
      name : TEXT*20;
    END Sample;
  END Objects;
END NoOidModel.
)";

const std::string kDateModel =
    ili2db::test::modelHead("DateModel", "2.4") +
    R"(
  TOPIC Objects =
    CLASS Sample =
      aDate : DATE;
      aTime : TIMEOFDAY;
      aDateTime : DATETIME;
    END Sample;
  END Objects;
END DateModel.
)";

RelationalModel plan(const std::string& model, const std::string& uri,
                     BackendCapabilities capabilities,
                     const MappingOptions& options = {}) {
    ili2db::test::CompiledModel compiled(uri, model);
    if (!compiled.success()) {
        throw ili2db::Ili2dbError(ili2db::ErrorCode::InvalidModel,
                                  "test model does not compile");
    }
    MappingPlanner planner(compiled.modelView(), options, capabilities);
    return planner.plan();
}

} // namespace

int main() {
    ili2db::test::TestContext context;

    // -- flat scalar mapping (postgres) ------------------------------------
    {
        const RelationalModel relational =
            plan(kFlatModel, "FlatModel.ili", postgresCapabilities());
        TEST_CHECK_EQ(context, relational.profile(),
                      std::string("ili2db-smart2-v1"));
        TEST_CHECK_EQ(context, relational.tables().size(), 1u);

        const TableMapping& table = relational.tables()[0];
        TEST_CHECK_EQ(context, table.sqlName, std::string("sample"));
        TEST_CHECK(context, table.kind == TableKind::Object);
        TEST_CHECK(context,
                   table.mappedClass &&
                       table.mappedClass->value ==
                           "FlatModel.Objects.Sample");

        // System columns: T_Id, T_basket, T_Ili_Tid (STANDARDOID -> text).
        const auto internalId = table.systemColumn(
            SystemColumnKind::InternalId);
        TEST_CHECK(context, internalId.has_value());
        if (internalId.has_value()) {
            const ColumnMapping& column = table.column(*internalId);
            TEST_CHECK(context,
                       column.logicalKind == LogicalColumnKind::Int64);
            TEST_CHECK(context, !column.nullable);
            TEST_CHECK(context, column.primaryKey);
        }
        const auto basket = table.systemColumn(SystemColumnKind::BasketId);
        TEST_CHECK(context, basket.has_value());
        const auto iliTid = table.systemColumn(SystemColumnKind::IliTid);
        TEST_CHECK(context, iliTid.has_value());
        if (iliTid.has_value()) {
            const ColumnMapping& column = table.column(*iliTid);
            TEST_CHECK(context,
                       column.logicalKind == LogicalColumnKind::String);
            TEST_CHECK(context, column.nullable);
        }

        // Property columns.
        const ClassMapping& klass =
            relational.classMapping(ili2db::model::ClassId("FlatModel.Objects.Sample"));
        TEST_CHECK(context, klass.properties.size() == 6u);
        TEST_CHECK(context, klass.oid.has_value());
        if (klass.oid.has_value()) {
            TEST_CHECK(context, !klass.oid->uuid);
            TEST_CHECK(context,
                       klass.oid->domain &&
                           klass.oid->domain->value ==
                               "INTERLIS.STANDARDOID");
        }

        // mandatory text -> nullable false, maxLength 10
        const auto idMapping =
            std::get_if<ScalarMapping>(&relational.propertyMapping(
                PropertyMappingId("FlatModel.Objects.Sample.id@FlatModel.Objects.Sample")));
        TEST_CHECK(context, idMapping != nullptr);
        if (idMapping != nullptr) {
            const ColumnMapping& column =
                table.column(idMapping->column);
            TEST_CHECK(context,
                       column.logicalKind == LogicalColumnKind::String);
            TEST_CHECK(context, !column.nullable);
            TEST_CHECK(context,
                       column.maxLength && *column.maxLength == 10u);
            TEST_CHECK(context,
                       idMapping->scalarKind == ili2db::model::ScalarKind::Text);
            TEST_CHECK_EQ(context, idMapping->path.canonicalKey(),
                          std::string(
                              "p:FlatModel.Objects.Sample.id"));
        }

        // int32 vs int64 selection
        const auto count =
            std::get_if<ScalarMapping>(&relational.propertyMapping(
                PropertyMappingId("FlatModel.Objects.Sample.count@FlatModel.Objects.Sample")));
        TEST_CHECK(context, count != nullptr);
        if (count != nullptr) {
            TEST_CHECK(context,
                       table.column(count->column).logicalKind ==
                           LogicalColumnKind::Int32);
        }
        const auto big =
            std::get_if<ScalarMapping>(&relational.propertyMapping(
                PropertyMappingId("FlatModel.Objects.Sample.big@FlatModel.Objects.Sample")));
        TEST_CHECK(context, big != nullptr);
        if (big != nullptr) {
            TEST_CHECK(context,
                       table.column(big->column).logicalKind ==
                           LogicalColumnKind::Int64);
        }

        // decimal with precision/scale
        const auto ratio =
            std::get_if<ScalarMapping>(&relational.propertyMapping(
                PropertyMappingId("FlatModel.Objects.Sample.ratio@FlatModel.Objects.Sample")));
        TEST_CHECK(context, ratio != nullptr);
        if (ratio != nullptr) {
            const ColumnMapping& column = table.column(ratio->column);
            TEST_CHECK(context,
                       column.logicalKind == LogicalColumnKind::Decimal);
            TEST_CHECK(context, column.decimal.has_value());
            TEST_CHECK(context,
                       column.decimal &&
                           column.decimal->precision == 6u &&
                           column.decimal->scale == 2u);
        }

        // enum as text
        const auto color =
            std::get_if<ScalarMapping>(&relational.propertyMapping(
                PropertyMappingId("FlatModel.Objects.Sample.color@FlatModel.Objects.Sample")));
        TEST_CHECK(context, color != nullptr);
        if (color != nullptr) {
            TEST_CHECK(context,
                       table.column(color->column).logicalKind ==
                           LogicalColumnKind::String);
            TEST_CHECK(context,
                       color->scalarKind ==
                           ili2db::model::ScalarKind::Enumeration);
        }

        // boolean
        const auto flag =
            std::get_if<ScalarMapping>(&relational.propertyMapping(
                PropertyMappingId("FlatModel.Objects.Sample.flag@FlatModel.Objects.Sample")));
        TEST_CHECK(context, flag != nullptr);
        if (flag != nullptr) {
            TEST_CHECK(context,
                       table.column(flag->column).logicalKind ==
                           LogicalColumnKind::Boolean);
        }

        // validator invariants hold (plan() already validates)
        // canonical json + fingerprint
        const std::string json = relational.canonicalJson();
        TEST_CHECK(context, !json.empty());
        TEST_CHECK(context, json.find("\"format\": "
                                      "\"ili2db-inspect-mapping\"") !=
                                std::string::npos);
        const std::string fingerprint = relational.fingerprint();
        TEST_CHECK_EQ(context, fingerprint.size(), 16u);
    }

    // -- UUID OID: postgres stores native uuid, gpkg stores text -----------
    {
        const RelationalModel postgresModel =
            plan(kUuidModel, "UuidModel.ili", postgresCapabilities());
        const TableMapping& postgresTable = postgresModel.tables()[0];
        const auto pgTid = postgresTable.systemColumn(
            SystemColumnKind::IliTid);
        TEST_CHECK(context, pgTid.has_value());
        if (pgTid.has_value()) {
            TEST_CHECK(context,
                       postgresTable.column(*pgTid).logicalKind ==
                           LogicalColumnKind::Uuid);
        }
        TEST_CHECK(context,
                   postgresModel
                       .classMapping(ili2db::model::ClassId(
                           "UuidModel.Objects.Sample"))
                       .oid->uuid);

        const RelationalModel gpkgModel =
            plan(kUuidModel, "UuidModel.ili", geoPackageCapabilities());
        const TableMapping& gpkgTable = gpkgModel.tables()[0];
        const auto gpkgTid =
            gpkgTable.systemColumn(SystemColumnKind::IliTid);
        TEST_CHECK(context, gpkgTid.has_value());
        if (gpkgTid.has_value()) {
            TEST_CHECK(context,
                       gpkgTable.column(*gpkgTid).logicalKind ==
                           LogicalColumnKind::String);
        }
    }

    // -- no OID: no T_Ili_Tid ----------------------------------------------
    {
        const RelationalModel relational =
            plan(kNoOidModel, "NoOidModel.ili", postgresCapabilities());
        const TableMapping& table = relational.tables()[0];
        TEST_CHECK(context,
                   !table.systemColumn(SystemColumnKind::IliTid)
                        .has_value());
        TEST_CHECK(context,
                   !relational.classMapping(ili2db::model::ClassId(
                                        "NoOidModel.Objects.Sample"))
                        .oid.has_value());
    }

    // -- options: persistBasket / persistTransferIds disable system
    //    columns ----------------------------------------------------------
    {
        MappingOptions options;
        options.persistBasket = false;
        options.persistTransferIds = false;
        const RelationalModel relational =
            plan(kFlatModel, "FlatModel.ili", postgresCapabilities(),
                 options);
        const TableMapping& table = relational.tables()[0];
        TEST_CHECK(context,
                   !table.systemColumn(SystemColumnKind::BasketId)
                        .has_value());
        TEST_CHECK(context,
                   !table.systemColumn(SystemColumnKind::IliTid)
                        .has_value());
        TEST_CHECK(context,
                   table.systemColumn(SystemColumnKind::InternalId)
                       .has_value());
    }

    // -- formatted date/time lowering --------------------------------------
    {
        const RelationalModel relational =
            plan(kDateModel, "DateModel.ili", postgresCapabilities());
        const TableMapping& table = relational.tables()[0];
        const auto kindOf = [&](const char* property) {
            const auto mapping = std::get_if<ScalarMapping>(
                &relational.propertyMapping(PropertyMappingId(
                    std::string("DateModel.Objects.Sample.") + property +
                    "@DateModel.Objects.Sample")));
            return table.column(mapping->column).logicalKind;
        };
        TEST_CHECK(context, kindOf("aDate") == LogicalColumnKind::Date);
        TEST_CHECK(context, kindOf("aTime") == LogicalColumnKind::Time);
        TEST_CHECK(context,
                   kindOf("aDateTime") == LogicalColumnKind::Timestamp);
    }

    // -- unsupported profile fails closed ----------------------------------
    {
        ili2db::test::CompiledModel compiled("FlatModel.ili", kFlatModel);
        TEST_CHECK(context, compiled.success());
        MappingOptions options;
        options.profile = "ili2db-smart1";
        MappingPlanner planner(compiled.modelView(), options,
                               postgresCapabilities());
        bool threw = false;
        try {
            (void)planner.plan();
        } catch (const ili2db::Ili2dbError& error) {
            threw = true;
            TEST_CHECK(context,
                       error.code() ==
                           ili2db::ErrorCode::UnsupportedMappingProfile);
        }
        TEST_CHECK(context, threw);
    }

    // -- determinism: 100 plans yield byte-identical canonical JSON --------
    {
        ili2db::test::CompiledModel compiled("FlatModel.ili", kFlatModel);
        TEST_CHECK(context, compiled.success());
        std::string reference;
        for (int i = 0; i < 100; ++i) {
            MappingPlanner planner(compiled.modelView(), MappingOptions{},
                                   postgresCapabilities());
            const std::string json = planner.plan().canonicalJson();
            if (i == 0) {
                reference = json;
            } else {
                TEST_CHECK(context, json == reference);
            }
        }
        // gpkg planning is equally deterministic
        MappingPlanner planner(compiled.modelView(), MappingOptions{},
                               geoPackageCapabilities());
        const std::string gpkgReference = planner.plan().canonicalJson();
        for (int i = 0; i < 10; ++i) {
            MappingPlanner again(compiled.modelView(), MappingOptions{},
                                 geoPackageCapabilities());
            TEST_CHECK(context,
                       again.plan().canonicalJson() == gpkgReference);
        }
    }

    return ili2db::test::exitCode(context);
}
