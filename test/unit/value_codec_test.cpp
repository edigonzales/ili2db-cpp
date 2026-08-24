// Phase 6 unit tests: ValueCodec lexeme <-> DbValue conversion (strict
// booleans, integer overflow, lossless decimals, UUID normalization,
// base64 BLACKBOX BINARY). Pure unit test, no database.

#include "ModelTestUtil.h"
#include "TestFramework.h"

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingCatalog.h"
#include "ili2db/mapping/MappingPlanner.h"
#include "ili2db/transfer/ValueCodec.h"

#include <cstdint>
#include <map>
#include <string>
#include <variant>

namespace {

using ili2db::Bytes;
using ili2db::db::DbValue;
using ili2db::mapping::MappingCatalog;
using ili2db::mapping::MappingOptions;
using ili2db::mapping::MappingPlanner;
using ili2db::mapping::RelationalModel;
using ili2db::mapping::ScalarMapping;
using ili2db::test::CompiledModel;
using ili2db::test::modelHead;
using ili2db::transfer::ValueCodec;

std::map<std::string, ScalarMapping> scalarMappings(
    const RelationalModel& model) {
    std::map<std::string, ScalarMapping> result;
    for (const auto& property : model.properties()) {
        if (const auto* scalar =
                std::get_if<ScalarMapping>(&property)) {
            // Property FQN suffix (last segment) is the attribute name.
            const std::string& fqn = scalar->property.value;
            const std::size_t dot = fqn.find_last_of('.');
            result[fqn.substr(dot + 1)] = *scalar;
        }
    }
    return result;
}

void testScalarDecoding(ili2db::test::TestContext& context) {
    CompiledModel model(
        "Codec.ili",
        modelHead("Codec", "2.4") +
            "  TOPIC Objects =\n"
            "    CLASS Sample =\n"
            "      flag : BOOLEAN;\n"
            "      smallInt : 0 .. 100;\n"
            "      bigInt : -9007199254740993 .. 9007199254740992;\n"
            "      amount : 0.00 .. 999999.99;\n"
            "      factor : NUMERIC;\n"
            "      label : TEXT*40;\n"
            "      code : (one, two);\n"
            "      uid : INTERLIS.UUIDOID;\n"
            "      payload : BLACKBOX BINARY;\n"
            "    END Sample;\n"
            "  END Objects;\n"
            "END Codec.\n");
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
    const auto mappings = scalarMappings(planned);
    const auto at = [&](const char* name) -> const ScalarMapping& {
        return mappings.at(name);
    };

    // Booleans are strict (04 §10).
    TEST_CHECK(context, std::get<bool>(
        codec.decodePrimitive("true", at("flag"))));
    TEST_CHECK(context, !std::get<bool>(
        codec.decodePrimitive("false", at("flag"))));
    TEST_CHECK_THROWS_AS(context,
                         codec.decodePrimitive("1", at("flag")),
                         ili2db::Ili2dbError);

    // Integers with overflow checks; model-level range constraints are
    // validation (ilivalidator), not import (04 §28).
    TEST_CHECK_EQ(context, std::get<std::int32_t>(
        codec.decodePrimitive("42", at("smallInt"))), 42);
    TEST_CHECK_THROWS_AS(context,
                         codec.decodePrimitive("3000000000", at("smallInt")),
                         ili2db::Ili2dbError);
    TEST_CHECK_EQ(context, std::get<std::int64_t>(
        codec.decodePrimitive("9007199254740992", at("bigInt"))),
        static_cast<std::int64_t>(9007199254740992LL));

    // Decimals are lossless text.
    {
        const DbValue value =
            codec.decodePrimitive("123.450", at("amount"));
        const auto* decimal = std::get_if<ili2db::db::DecimalValue>(&value);
        TEST_CHECK(context, decimal != nullptr);
        if (decimal != nullptr) {
            TEST_CHECK_EQ(context, decimal->text, std::string("123.450"));
        }
    }

    // Doubles with strict parsing.
    TEST_CHECK(context, std::get<double>(
        codec.decodePrimitive("1.5", at("factor"))) == 1.5);
    TEST_CHECK_THROWS_AS(context,
                         codec.decodePrimitive("nan", at("factor")),
                         ili2db::Ili2dbError);

    // Text and enumeration lexemes pass through.
    TEST_CHECK_EQ(context, std::get<std::string>(
        codec.decodePrimitive("hello", at("label"))), std::string("hello"));
    TEST_CHECK_EQ(context, std::get<std::string>(
        codec.decodePrimitive("one", at("code"))), std::string("one"));

    // BLACKBOX BINARY base64 decoding (XTF serialization).
    {
        const DbValue value =
            codec.decodePrimitive("AAE=", at("payload"));
        const auto* bytes = std::get_if<Bytes>(&value);
        TEST_CHECK(context, bytes != nullptr);
        if (bytes != nullptr) {
            TEST_CHECK_EQ(context, bytes->size(), 2U);
            TEST_CHECK(context, (*bytes)[0] == 0 && (*bytes)[1] == 1);
        }
    }
    TEST_CHECK_THROWS_AS(context,
                         codec.decodePrimitive("AA", at("payload")),
                         ili2db::Ili2dbError);
}

void testOptionalAndEncode(ili2db::test::TestContext& context) {
    CompiledModel model(
        "Codec.ili",
        modelHead("Codec", "2.4") +
            "  TOPIC Objects =\n"
            "    CLASS Sample =\n"
            "      flag : BOOLEAN;\n"
            "      smallInt : 0 .. 100;\n"
            "      label : TEXT*40;\n"
            "    END Sample;\n"
            "  END Objects;\n"
            "END Codec.\n");
    MappingOptions options;
    MappingPlanner planner(model.modelView(), options,
                           ili2db::mapping::postgresCapabilities());
    const RelationalModel planned = planner.plan();
    const MappingCatalog catalog =
        MappingCatalog::fromRelationalModel(planned);
    const ValueCodec codec(catalog);
    const auto mappings = scalarMappings(planned);

    // Optional decoding: nullopt in, nullopt out; never an empty string.
    const auto none = codec.decodeOptionalPrimitive(
        std::nullopt, mappings.at("label"));
    TEST_CHECK(context, !none.has_value());

    // Encode roundtrips.
    TEST_CHECK_EQ(context, codec.encodePrimitive(DbValue{true},
                                                 mappings.at("flag")),
                  std::string("true"));
    TEST_CHECK_EQ(context,
                  codec.encodePrimitive(DbValue{std::int32_t{7}},
                                        mappings.at("smallInt")),
                  std::string("7"));
    TEST_CHECK_EQ(context,
                  codec.encodePrimitive(DbValue{std::string("text")},
                                        mappings.at("label")),
                  std::string("text"));
}

} // namespace

int main() {
    ili2db::test::TestContext context;
    testScalarDecoding(context);
    testOptionalAndEncode(context);
    return ili2db::test::exitCode(context);
}
