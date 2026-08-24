// Phase 5 unit tests: SchemaLowerer produces the expected physical schema
// IR (tables, columns, types, PK/FK, indexes, metadata tables) from the
// RelationalModel, without any database connection.

#include "ModelTestUtil.h"
#include "TestFramework.h"

#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/schema/SchemaLowerer.h"

#include <cstdlib>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace {

using ili2db::mapping::MappingOptions;
using ili2db::mapping::MappingPlanner;
using ili2db::mapping::RelationalModel;
using ili2db::schema::Backend;
using ili2db::schema::Column;
using ili2db::schema::DataType;
using ili2db::schema::GeometryType;
using ili2db::schema::Schema;
using ili2db::schema::SchemaLowerer;
using ili2db::schema::Table;
using ili2db::test::CompiledModel;
using ili2db::test::modelHead;

const Table* findTable(const Schema& schema, const std::string& name) {
    for (const Table& table : schema.tables) {
        if (table.name.name() == name) {
            return &table;
        }
    }
    return nullptr;
}

const Column* findColumn(const Table& table, const std::string& name) {
    for (const Column& column : table.columns) {
        if (column.name.name() == name) {
            return &column;
        }
    }
    return nullptr;
}

RelationalModel plan(CompiledModel& model,
                     const std::optional<std::string>& defaultCrs = {}) {
    MappingOptions options;
    if (defaultCrs.has_value()) {
        ili2db::mapping::CrsBinding binding;
        const std::size_t colon = defaultCrs->find(':');
        binding.authority = defaultCrs->substr(0, colon);
        binding.code = std::atoi(defaultCrs->substr(colon + 1).c_str());
        options.defaultCrs = binding;
    }
    MappingPlanner planner(model.modelView(), options,
                           ili2db::mapping::postgresCapabilities());
    return planner.plan();
}

void testFlatScalarTable(ili2db::test::TestContext& context) {
    CompiledModel model("ScalarBasics.ili",
                        modelHead("ScalarBasics", "2.3") +
                            "  DOMAIN\n"
                            "    Color = (red, green, blue);\n"
                            "  TOPIC Scalars =\n"
                            "    CLASS Sample =\n"
                            "      boolAttr : BOOLEAN;\n"
                            "      textAttr : TEXT*40;\n"
                            "      mtextAttr : MTEXT;\n"
                            "      intAttr : 0 .. 2147483647;\n"
                            "      bigIntAttr : -9007199254740993 .. "
                            "9007199254740992;\n"
                            "      decimalAttr : 0.0 .. 999999.99;\n"
                            "      colorAttr : Color;\n"
                            "    END Sample;\n"
                            "  END Scalars;\n"
                            "END ScalarBasics.\n");
    if (!model.success()) {
        ++context.failures;
        return;
    }

    const RelationalModel planned = plan(model);
    const Schema schema = SchemaLowerer(Backend::Postgres).lower(planned);

    const Table* sample = findTable(schema, "sample");
    TEST_CHECK(context, sample != nullptr);
    if (sample == nullptr) {
        return;
    }
    TEST_CHECK_EQ(context, sample->columns.size(), 9U);

    const Column* tId = findColumn(*sample, "t_id");
    TEST_CHECK(context, tId != nullptr);
    if (tId != nullptr) {
        TEST_CHECK(context, std::holds_alternative<
                                 ili2db::schema::Int64Type>(tId->type));
        TEST_CHECK(context, !tId->nullable);
        TEST_CHECK(context, tId->autoIncrement);
        // Java-compatible shared sequence default (ADR-0003).
        TEST_CHECK(context, tId->defaultExpression.has_value());
        if (tId->defaultExpression.has_value()) {
            TEST_CHECK_EQ(context, *tId->defaultExpression,
                          std::string("nextval('t_ili2db_seq')"));
        }
    }
    TEST_CHECK(context, !sample->primaryKey.columns.empty());
    TEST_CHECK_EQ(context, sample->primaryKey.columns[0].name(),
                  std::string("t_id"));
    TEST_CHECK_EQ(context, sample->primaryKey.name.value_or(""),
                  std::string("sample_pkey"));

    const Column* boolAttr = findColumn(*sample, "boolattr");
    TEST_CHECK(context, boolAttr != nullptr);
    if (boolAttr != nullptr) {
        TEST_CHECK(context, std::holds_alternative<
                                ili2db::schema::BooleanType>(boolAttr->type));
        TEST_CHECK(context, boolAttr->nullable);
    }

    const Column* textAttr = findColumn(*sample, "textattr");
    TEST_CHECK(context, textAttr != nullptr);
    if (textAttr != nullptr) {
        const auto* varchar =
            std::get_if<ili2db::schema::VarcharType>(&textAttr->type);
        TEST_CHECK(context, varchar != nullptr);
        if (varchar != nullptr) {
            TEST_CHECK_EQ(context, varchar->length, 40U);
        }
    }

    const Column* mtextAttr = findColumn(*sample, "mtextattr");
    TEST_CHECK(context, mtextAttr != nullptr);
    if (mtextAttr != nullptr) {
        TEST_CHECK(context, std::holds_alternative<
                                ili2db::schema::TextType>(mtextAttr->type));
    }

    const Column* intAttr = findColumn(*sample, "intattr");
    TEST_CHECK(context, intAttr != nullptr);
    if (intAttr != nullptr) {
        TEST_CHECK(context, std::holds_alternative<
                                ili2db::schema::Int32Type>(intAttr->type));
    }

    const Column* bigIntAttr = findColumn(*sample, "bigintattr");
    TEST_CHECK(context, bigIntAttr != nullptr);
    if (bigIntAttr != nullptr) {
        TEST_CHECK(context, std::holds_alternative<
                                ili2db::schema::Int64Type>(bigIntAttr->type));
    }

    const Column* decimalAttr = findColumn(*sample, "decimalattr");
    TEST_CHECK(context, decimalAttr != nullptr);
    if (decimalAttr != nullptr) {
        const auto* decimal =
            std::get_if<ili2db::schema::DecimalType>(&decimalAttr->type);
        TEST_CHECK(context, decimal != nullptr);
        if (decimal != nullptr) {
            TEST_CHECK_EQ(context, decimal->precision, 8U);
            TEST_CHECK_EQ(context, decimal->scale, 2U);
        }
    }
}

void testMetadataTables(ili2db::test::TestContext& context) {
    CompiledModel model("ScalarBasics.ili",
                        modelHead("ScalarBasics", "2.3") +
                            "  TOPIC Scalars =\n"
                            "    CLASS Sample =\n"
                            "      name : TEXT*20;\n"
                            "    END Sample;\n"
                            "  END Scalars;\n"
                            "END ScalarBasics.\n");
    const RelationalModel planned = plan(model);
    const Schema schema = SchemaLowerer(Backend::Postgres).lower(planned);

    std::size_t metadataTables = 0;
    for (const Table& table : schema.tables) {
        if (table.name.name().rfind("t_ili2db_", 0) == 0) {
            ++metadataTables;
        }
    }
    TEST_CHECK_EQ(context, metadataTables, 10U);

    // Deterministic order (02-architecture.md §14).
    const std::vector<std::string> expectedOrder = {
        "t_ili2db_attrname", "t_ili2db_basket", "t_ili2db_classname",
        "t_ili2db_column_prop", "t_ili2db_dataset", "t_ili2db_inheritance",
        "t_ili2db_model", "t_ili2db_settings", "t_ili2db_table_prop",
        "t_ili2db_trafo"};
    std::size_t index = 0;
    for (const Table& table : schema.tables) {
        if (table.name.name().rfind("t_ili2db_", 0) == 0) {
            TEST_CHECK(context, index < expectedOrder.size() &&
                                    table.name.name() == expectedOrder[index]);
            ++index;
        }
    }

    const Table* dataset = findTable(schema, "t_ili2db_dataset");
    TEST_CHECK(context, dataset != nullptr);
    if (dataset != nullptr) {
        const Column* tId = findColumn(*dataset, "t_id");
        TEST_CHECK(context, tId != nullptr);
        if (tId != nullptr) {
            // Metadata ids are plain bigint without default: Java writes
            // them explicitly (ADR-0003).
            TEST_CHECK(context, !tId->autoIncrement);
            TEST_CHECK(context, !tId->defaultExpression.has_value());
        }
        const Column* datasetName = findColumn(*dataset, "datasetname");
        TEST_CHECK(context, datasetName != nullptr);
        if (datasetName != nullptr) {
            TEST_CHECK(context, !datasetName->nullable);
        }
    }

    // One schema-wide Java-compatible sequence for the object T_Id.
    TEST_CHECK_EQ(context, schema.sequences.size(), 1U);
    if (schema.sequences.size() == 1) {
        TEST_CHECK_EQ(context, schema.sequences[0].name.name(),
                      std::string("t_ili2db_seq"));
    }
}

void testGeometryLowering(ili2db::test::TestContext& context) {
    CompiledModel model(
        "Geo.ili",
        modelHead("Geo", "2.3") +
            "  DOMAIN\n"
            "    Coord2 = COORD 2460000.000 .. 2870000.000 [m],\n"
            "      1045000.000 .. 1310000.000 [m];\n"
            "    Coord3 = COORD 2460000.000 .. 2870000.000 [m],\n"
            "      1045000.000 .. 1310000.000 [m],\n"
            "      0.000 .. 5000.000 [m];\n"
            "  TOPIC Objects =\n"
            "    CLASS Geo =\n"
            "      point : Coord2;\n"
            "      point3 : Coord3;\n"
            "      polyline : POLYLINE WITH (STRAIGHTS) VERTEX Coord2;\n"
            "      arcPolyline : POLYLINE WITH (STRAIGHTS, ARCS) VERTEX "
            "Coord2;\n"
            "      surface : SURFACE WITH (STRAIGHTS) VERTEX Coord2;\n"
            "      multiSurface : MULTISURFACE WITH (STRAIGHTS) VERTEX "
            "Coord2;\n"
            "    END Geo;\n"
            "  END Objects;\n"
            "END Geo.\n");
    const RelationalModel planned = plan(model, "EPSG:21781");
    const Schema schema = SchemaLowerer(Backend::Postgres).lower(planned);

    const Table* geo = findTable(schema, "geo");
    TEST_CHECK(context, geo != nullptr);
    if (geo == nullptr) {
        return;
    }

    // "point" is an SQL reserved word; the Java-compatible naming profile
    // prefixes it with "a" (03-object-relational-mapping.md §17).
    const Column* point = findColumn(*geo, "apoint");
    TEST_CHECK(context, point != nullptr);
    if (point != nullptr) {
        const auto* geometry =
            std::get_if<GeometryType>(&point->type);
        TEST_CHECK(context, geometry != nullptr);
        if (geometry != nullptr) {
            TEST_CHECK(context, geometry->kind ==
                                    ili2db::schema::GeometryKind::Point);
            TEST_CHECK_EQ(context, geometry->dimension, 2);
            TEST_CHECK_EQ(context, geometry->srid, 21781);
        }
    }

    const Column* point3 = findColumn(*geo, "point3");
    TEST_CHECK(context, point3 != nullptr);
    if (point3 != nullptr) {
        const auto* geometry =
            std::get_if<GeometryType>(&point3->type);
        TEST_CHECK(context, geometry != nullptr);
        if (geometry != nullptr) {
            TEST_CHECK_EQ(context, geometry->dimension, 3);
        }
    }

    const Column* arcPolyline = findColumn(*geo, "arcpolyline");
    TEST_CHECK(context, arcPolyline != nullptr);
    if (arcPolyline != nullptr) {
        const auto* geometry =
            std::get_if<GeometryType>(&arcPolyline->type);
        TEST_CHECK(context, geometry != nullptr);
        if (geometry != nullptr) {
            TEST_CHECK(context, geometry->kind ==
                                    ili2db::schema::GeometryKind::
                                        CompoundCurve);
        }
    }
}

void testStructureForeignKeys(ili2db::test::TestContext& context) {
    CompiledModel model(
        "Structs.ili",
        modelHead("Structs", "2.3") +
            "  TOPIC T =\n"
            "    STRUCTURE Address =\n"
            "      street : TEXT*40;\n"
            "      number : TEXT*10;\n"
            "    END Address;\n"
            "    CLASS Holder =\n"
            "      name : TEXT*20;\n"
            "      address : Address;\n"
            "    END Holder;\n"
            "  END T;\n"
            "END Structs.\n");
    if (!model.success()) {
        ++context.failures;
        return;
    }
    const RelationalModel planned = plan(model);
    const Schema schema = SchemaLowerer(Backend::Postgres).lower(planned);

    // The structure class Address gets its own table ("address"); the
    // parent link column "holder_address" references the parent t_id.
    const Table* holder = findTable(schema, "holder");
    const Table* address = findTable(schema, "address");
    TEST_CHECK(context, holder != nullptr);
    TEST_CHECK(context, address != nullptr);
    if (holder == nullptr || address == nullptr) {
        return;
    }

    TEST_CHECK(context, !address->primaryKey.columns.empty());
    TEST_CHECK(context, !address->foreignKeys.empty());
    if (!address->foreignKeys.empty()) {
        TEST_CHECK_EQ(context, address->foreignKeys[0].referencedTable.name(),
                      std::string("holder"));
        TEST_CHECK_EQ(context,
                      address->foreignKeys[0].referencedColumns[0].name(),
                      std::string("t_id"));
        TEST_CHECK_EQ(context, address->foreignKeys[0].columns[0].name(),
                      std::string("holder_address"));
    }
    // Parent link is indexed (Java createFkIdx default).
    TEST_CHECK(context, !address->indexes.empty());
}

} // namespace

int main() {
    ili2db::test::TestContext context;
    testFlatScalarTable(context);
    testMetadataTables(context);
    testGeometryLowering(context);
    testStructureForeignKeys(context);
    return ili2db::test::exitCode(context);
}
