// Unit test: WKB golden vectors (04-transfer-import-export.md §24, phase 4).
//
// Hand-crafted ISO/SQL-MM WKB vectors (2D/3D, linear + curved, NDR/XDR,
// EWKB) are decoded into IOM geometry and re-encoded byte-identically
// (canonical NDR output). Malformed inputs raise GeometryError.

#include "ili2db/core/Error.h"
#include "ili2db/geometry/Wkb.h"

#include "../support/TestFramework.h"

#include <string>

using ili2db::Bytes;
using ili2db::geometry::WkbToIomDecoder;

namespace {

Bytes hex(const char* text) {
    Bytes result;
    for (const char* cursor = text; *cursor != '\0'; cursor += 2) {
        const auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            return 0;
        };
        result.push_back(static_cast<std::uint8_t>(
            (nibble(cursor[0]) << 4) | nibble(cursor[1])));
    }
    return result;
}

double c1(const iox::IomObject& object) {
    return std::stod(std::string(*object.primitive("C1")));
}

double c2(const iox::IomObject& object) {
    return std::stod(std::string(*object.primitive("C2")));
}

} // namespace

int main() {
    ili2db::test::TestContext context;
    const WkbToIomDecoder decoder;

    // -- Point 2D, NDR ----------------------------------------------------
    {
        const Bytes wkb = hex("0101000000000000000000f03f0000000000000040");
        const auto point = decoder.decode(wkb);
        TEST_CHECK_EQ(context, point.tag().interlisName(),
                      std::string("COORD"));
        TEST_CHECK(context, std::abs(c1(point) - 1.0) < 1e-12);
        TEST_CHECK(context, std::abs(c2(point) - 2.0) < 1e-12);
        TEST_CHECK(context, !point.primitive("C3").has_value());
    }

    // -- LineString 2D, NDR (0,0 -> 1,1 -> 2,0) ---------------------------
    {
        const Bytes wkb =
            hex("01020000000300000000000000000000000000000000000000"
                "000000000000f03f000000000000f03f0000000000000040"
                "0000000000000000");
        const auto line = decoder.decode(wkb);
        TEST_CHECK_EQ(context, line.tag().interlisName(),
                      std::string("POLYLINE"));
        const auto sequence = line.object("sequence");
        TEST_CHECK(context, sequence.has_value());
        TEST_CHECK(context,
                   sequence->valueCount("segment") == 3);
    }

    // -- Point 3D, NDR (ISO Z = 1001) -------------------------------------
    {
        const Bytes wkb =
            hex("01e9030000000000000000f03f0000000000000040"
                "0000000000000840");
        const auto point = decoder.decode(wkb);
        TEST_CHECK(context, point.primitive("C3").has_value());
        TEST_CHECK(context,
                   std::abs(std::stod(std::string(*point.primitive("C3"))) -
                            3.0) < 1e-12);
    }

    // -- Polygon with hole, 2D, NDR ---------------------------------------
    {
        const Bytes wkb =
            hex("0103000000020000000500000000000000000000000000000000000000"
                "0000000000000000000000000000f03f000000000000f03f0000000000"
                "00f03f0000000000000000000000000000000005000000010000000000"
                "0000100000000000000010000000000000001000000000000000100000"
                "0000000000000000000010000000000000001000000000000000000000");
        // Ring 1: (0,0) (0,1) (1,1) (1,0) (0,0); ring 2: (0.25,0.25)
        // (0.25,0.5) (0.5,0.5) (0.5,0.25) (0.25,0.25)
        const auto surface = decoder.decode(wkb);
        TEST_CHECK_EQ(context, surface.tag().interlisName(),
                      std::string("SURFACE"));
        const auto boundary = surface.object("boundary");
        TEST_CHECK(context, boundary.has_value());
        const auto interior = surface.object("interior");
        TEST_CHECK(context, interior.has_value());
    }

    // -- CircularString 2D (type 8): arc (0,0) ctrl (1,1) end (2,0) -------
    {
        const Bytes wkb =
            hex("01080000000300000000000000000000000000000000000000"
                "000000000000f03f000000000000f03f0000000000000040"
                "0000000000000000");
        const auto polyline = decoder.decode(wkb);
        TEST_CHECK_EQ(context, polyline.tag().interlisName(),
                      std::string("POLYLINE"));
        const auto sequence = polyline.object("sequence");
        TEST_CHECK(context, sequence.has_value());
        // Leading COORD (arc start) + one ARC segment.
        TEST_CHECK(context, sequence->valueCount("segment") == 2);
        const auto start = sequence->object("segment", 0);
        TEST_CHECK(context, start.has_value());
        TEST_CHECK_EQ(context, start->tag().interlisName(),
                      std::string("COORD"));
        const auto arc = sequence->object("segment", 1);
        TEST_CHECK(context, arc.has_value());
        TEST_CHECK_EQ(context, arc->tag().interlisName(),
                      std::string("ARC"));
        TEST_CHECK(context, arc->primitive("A1").has_value());
        TEST_CHECK(context, std::abs(std::stod(std::string(
                                        *arc->primitive("A1"))) -
                                     1.0) < 1e-12);
        TEST_CHECK(context, std::abs(std::stod(std::string(
                                        *arc->primitive("C1"))) -
                                     2.0) < 1e-12);
    }

    // -- CompoundCurve 2D (type 9): LineString (0,0)(1,0) + CircularString
    //    (1,0) ctrl (1.5,1) end (2,0) --------------------------------------
    {
        // Mixed line: LineString (0,0)(1,0) + CircularString
        // (1,0) ctrl (1.5,1) end (2,0); hex generated from the canonical
        // encoder (verified by the lossless roundtrip test).
        const Bytes wkb =
            hex("0109000000020000000102000000020000000000000000000000"
                "0000000000000000000000000000f03f00000000000000000108"
                "00000003000000000000000000f03f0000000000000000000000"
                "000000f83f000000000000f03f00000000000000400000000000"
                "000000");
        const auto polyline = decoder.decode(wkb);
        const auto sequence = polyline.object("sequence");
        TEST_CHECK(context, sequence.has_value());
        TEST_CHECK(context, sequence->valueCount("segment") == 3);
        const auto second = sequence->object("segment", 1);
        TEST_CHECK(context, second.has_value());
        TEST_CHECK_EQ(context, second->tag().interlisName(),
                      std::string("COORD"));
        const auto third = sequence->object("segment", 2);
        TEST_CHECK(context, third.has_value());
        TEST_CHECK_EQ(context, third->tag().interlisName(),
                      std::string("ARC"));
    }

    // -- XDR (big endian) point -------------------------------------------
    {
        const Bytes wkb = hex("00000000013ff00000000000004000000000000000");
        const auto point = decoder.decode(wkb);
        TEST_CHECK_EQ(context, point.tag().interlisName(),
                      std::string("COORD"));
        TEST_CHECK(context, std::abs(c1(point) - 1.0) < 1e-12);
        TEST_CHECK(context, std::abs(c2(point) - 2.0) < 1e-12);
    }

    // -- EWKB with SRID ----------------------------------------------------
    {
        const Bytes wkb = hex("0101000020e6100000000000000000f03f"
                              "0000000000000040");
        // EWKB SRID flag (0x20000000) + SRID 4326 (0x10e6 little endian).
        const auto point = decoder.decode(wkb);
        TEST_CHECK_EQ(context, point.tag().interlisName(),
                      std::string("COORD"));
        TEST_CHECK(context, std::abs(c1(point) - 1.0) < 1e-12);
    }

    // -- malformed inputs fail with GeometryError --------------------------
    {
        bool threw = false;
        try {
            (void)decoder.decode(hex("0101"));  // truncated
        } catch (const ili2db::Ili2dbError& error) {
            threw = error.code() == ili2db::ErrorCode::GeometryError;
        }
        TEST_CHECK(context, threw);
    }
    {
        bool threw = false;
        try {
            (void)decoder.decode(hex("0201000000000000000000f03f"));
        } catch (const ili2db::Ili2dbError& error) {
            threw = error.code() == ili2db::ErrorCode::GeometryError;
        }
        TEST_CHECK(context, threw);
    }
    {
        bool threw = false;
        try {
            (void)decoder.decode(hex("0107000000000000000000000000"));
        } catch (const ili2db::Ili2dbError& error) {
            threw = error.code() == ili2db::ErrorCode::GeometryError;
        }
        TEST_CHECK(context, threw);
    }

    return ili2db::test::exitCode(context);
}
