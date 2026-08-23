// Unit test: typed error infrastructure (08-class-and-api-specification.md
// §A.2). Errors must carry code, message and fachlicher Kontext
// (AGENTS.md §13).

#include "ili2db/core/Error.h"

#include "../support/TestFramework.h"

#include <cstring>
#include <string>
#include <type_traits>

int main() {
    ili2db::test::TestContext context;

    // code names: every code has a distinct, non-empty name
    const ili2db::ErrorCode codes[] = {
        ili2db::ErrorCode::InvalidArgument,
        ili2db::ErrorCode::InvalidModel,
        ili2db::ErrorCode::UnsupportedFeature,
        ili2db::ErrorCode::UnsupportedMappingProfile,
        ili2db::ErrorCode::MappingInvariantViolation,
        ili2db::ErrorCode::MetadataMissing,
        ili2db::ErrorCode::MetadataMismatch,
        ili2db::ErrorCode::SchemaMismatch,
        ili2db::ErrorCode::DatabaseError,
        ili2db::ErrorCode::TransferError,
        ili2db::ErrorCode::ReferenceResolutionError,
        ili2db::ErrorCode::GeometryError,
    };
    for (std::size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i) {
        const char* name = ili2db::errorCodeName(codes[i]);
        TEST_CHECK(context, name != nullptr);
        TEST_CHECK(context, std::strlen(name) > 0);
        TEST_CHECK(context, std::strcmp(name, "Unknown") != 0);
        for (std::size_t j = 0; j < i; ++j) {
            TEST_CHECK(context, std::strcmp(ili2db::errorCodeName(codes[i]),
                                            ili2db::errorCodeName(codes[j])) !=
                                   0);
        }
    }

    // default context is empty
    {
        ili2db::Ili2dbError error(ili2db::ErrorCode::InvalidModel,
                                  "model invalid");
        TEST_CHECK(context, error.code() == ili2db::ErrorCode::InvalidModel);
        TEST_CHECK_EQ(context, std::string(error.what()),
                      std::string("model invalid"));
        TEST_CHECK(context, !error.context().model.has_value());
        TEST_CHECK(context, !error.context().topic.has_value());
        TEST_CHECK(context, !error.context().classFqn.has_value());
        TEST_CHECK(context, !error.context().table.has_value());
        TEST_CHECK(context, !error.context().line.has_value());
    }

    // full context roundtrip
    {
        ili2db::ErrorContext ctx;
        ctx.model = std::string("DemoModel");
        ctx.topic = std::string("Objects");
        ctx.classFqn = std::string("DemoModel.Objects.Thing");
        ctx.propertyFqn = std::string("DemoModel.Objects.Thing.attr");
        ctx.basketId = std::string("BID-1");
        ctx.iliTid = std::string("thing-7");
        ctx.table = std::string("thing");
        ctx.column = std::string("attr");
        ctx.source = std::string("data.xtf");
        ctx.line = 42;
        ctx.columnNumber = 7;

        ili2db::Ili2dbError error(
            ili2db::ErrorCode::UnsupportedFeature,
            "Model.Topic.Class.attr uses transferable VIEW-valued property; "
            "profile ili2db-smart2-v1 does not support it",
            std::move(ctx));

        TEST_CHECK(context,
                   error.code() == ili2db::ErrorCode::UnsupportedFeature);
        const auto& c = error.context();
        TEST_CHECK(context, c.model && *c.model == "DemoModel");
        TEST_CHECK(context, c.topic && *c.topic == "Objects");
        TEST_CHECK(context,
                   c.classFqn && *c.classFqn == "DemoModel.Objects.Thing");
        TEST_CHECK(context,
                   c.propertyFqn &&
                       *c.propertyFqn == "DemoModel.Objects.Thing.attr");
        TEST_CHECK(context, c.basketId && *c.basketId == "BID-1");
        TEST_CHECK(context, c.iliTid && *c.iliTid == "thing-7");
        TEST_CHECK(context, c.table && *c.table == "thing");
        TEST_CHECK(context, c.column && *c.column == "attr");
        TEST_CHECK(context, c.source && *c.source == "data.xtf");
        TEST_CHECK(context, c.line && *c.line == 42);
        TEST_CHECK(context, c.columnNumber && *c.columnNumber == 7);
        TEST_CHECK(context,
                   std::string(error.what()).find("VIEW-valued") !=
                       std::string::npos);
    }

    // Ili2dbError is a std::runtime_error (catchable through the base)
    {
        try {
            throw ili2db::Ili2dbError(ili2db::ErrorCode::GeometryError,
                                      "geometry broken");
        } catch (const std::runtime_error& error) {
            TEST_CHECK(context,
                       std::string(error.what()) == "geometry broken");
        }
    }

    static_assert(std::is_final<ili2db::Ili2dbError>::value,
                  "Ili2dbError is specified as final");

    return ili2db::test::exitCode(context);
}
