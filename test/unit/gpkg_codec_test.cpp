// Unit test: GeoPackageBinary codec (05-database-backends.md §6.4, phase 4).

#include "ili2db/core/Error.h"
#include "ili2db/gpkg/GeoPackageGeometryCodec.h"

#include "../support/TestFramework.h"

#include <cmath>
#include <string>

using ili2db::Bytes;
using ili2db::gpkg::DecodedGeoPackageGeometry;
using ili2db::gpkg::Envelope;
using ili2db::gpkg::GeoPackageGeometryCodec;

namespace {

Bytes hex(const char* text) {
    Bytes result;
    for (const char* cursor = text; *cursor != '\0'; cursor += 2) {
        const auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            return c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10;
        };
        result.push_back(static_cast<std::uint8_t>(
            (nibble(cursor[0]) << 4) | nibble(cursor[1])));
    }
    return result;
}

} // namespace

int main() {
    ili2db::test::TestContext context;
    const GeoPackageGeometryCodec codec;

    // -- roundtrip without envelope (empty flag) --------------------------
    {
        const Bytes wkb = hex("0101000000000000000000f03f0000000000000040");
        const Bytes blob = codec.encode(wkb, 4326, nullptr);
        // "GP" + version 0 + flags 1 (little endian) + srs 4326.
        TEST_CHECK_EQ(context, blob.size(), 8u + wkb.size());
        TEST_CHECK(context, blob[0] == 'G' && blob[1] == 'P');
        TEST_CHECK(context, blob[2] == 0);
        TEST_CHECK(context, blob[3] == 1);

        const DecodedGeoPackageGeometry decoded = codec.decode(blob);
        TEST_CHECK(context, decoded.srsId == 4326);
        TEST_CHECK(context, decoded.empty);
        TEST_CHECK(context, decoded.littleEndian);
        TEST_CHECK(context, !decoded.envelope.has_value());
        TEST_CHECK(context, decoded.wkb == wkb);
    }

    // -- golden vector: point (1,2), EPSG:4326, little endian, empty ------
    {
        const Bytes blob =
            hex("47500001000000000000000000000000000000f03f0000000000000040");
        //             GP v0 flags|--srid=0--|   --wkb point (1,2)--
        const DecodedGeoPackageGeometry decoded = codec.decode(blob);
        TEST_CHECK(context, decoded.srsId == 0);
        TEST_CHECK(context, decoded.empty);
        TEST_CHECK(context, decoded.wkb.size() == 21);
    }

    // -- envelope roundtrip (XY) ------------------------------------------
    {
        Envelope envelope;
        envelope.minX = 2460000.5;
        envelope.maxX = 2870000.25;
        envelope.minY = 1045000.75;
        envelope.maxY = 1310000.0;
        const Bytes wkb = hex("0101000000000000000000f03f0000000000000040");
        const Bytes blob = codec.encode(wkb, 21781, &envelope);
        TEST_CHECK_EQ(context, blob.size(), 8u + 32u + wkb.size());
        TEST_CHECK(context, (blob[3] >> 1) == 1);  // XY indicator

        const DecodedGeoPackageGeometry decoded = codec.decode(blob);
        TEST_CHECK(context, !decoded.empty);
        TEST_CHECK(context, decoded.envelope.has_value());
        if (decoded.envelope.has_value()) {
            TEST_CHECK(context,
                       std::abs(decoded.envelope->minX - 2460000.5) < 1e-9);
            TEST_CHECK(context,
                       std::abs(decoded.envelope->maxY - 1310000.0) < 1e-9);
            TEST_CHECK(context, !decoded.envelope->hasZ());
            TEST_CHECK(context, !decoded.envelope->hasM());
        }
        TEST_CHECK(context, decoded.wkb == wkb);
    }

    // -- envelope with Z ---------------------------------------------------
    {
        Envelope envelope;
        envelope.minX = 0;
        envelope.maxX = 1;
        envelope.minY = 0;
        envelope.maxY = 1;
        envelope.minZ = 0;
        envelope.maxZ = 10;
        const Bytes wkb = hex("0101000000000000000000f03f0000000000000040");
        const Bytes blob = codec.encode(wkb, 0, &envelope);
        TEST_CHECK(context, (blob[3] >> 1) == 2);  // XYZ indicator
        const DecodedGeoPackageGeometry decoded = codec.decode(blob);
        TEST_CHECK(context, decoded.envelope.has_value());
        if (decoded.envelope.has_value()) {
            TEST_CHECK(context, decoded.envelope->hasZ());
            TEST_CHECK(context, !decoded.envelope->hasM());
            TEST_CHECK(context,
                       std::abs(*decoded.envelope->maxZ - 10.0) < 1e-9);
        }
    }

    // -- XDR input roundtrip ----------------------------------------------
    {
        const Bytes wkb = hex("00000000013ff00000000000004000000000000000");
        const Bytes blob = codec.encode(wkb, 0, nullptr);
        TEST_CHECK(context, blob[3] == 0);  // big endian flag
        const DecodedGeoPackageGeometry decoded = codec.decode(blob);
        TEST_CHECK(context, !decoded.littleEndian);
        TEST_CHECK(context, decoded.wkb == wkb);
    }

    // -- malformed blobs ---------------------------------------------------
    {
        bool threw = false;
        try {
            (void)codec.decode(hex("00010203"));
        } catch (const ili2db::Ili2dbError& error) {
            threw = error.code() == ili2db::ErrorCode::GeometryError;
        }
        TEST_CHECK(context, threw);
    }
    {
        bool threw = false;
        try {
            (void)codec.decode(hex("4750010100000000"));
        } catch (const ili2db::Ili2dbError& error) {
            threw = error.code() == ili2db::ErrorCode::GeometryError;
        }
        TEST_CHECK(context, threw);
    }
    {
        bool threw = false;
        try {
            (void)codec.decode(hex("4750011700000000"));
        } catch (const ili2db::Ili2dbError& error) {
            threw = error.code() == ili2db::ErrorCode::GeometryError;
        }
        TEST_CHECK(context, threw);
    }
    {
        bool threw = false;
        try {
            const Bytes empty;
            (void)codec.encode(empty, 0, nullptr);
        } catch (const ili2db::Ili2dbError& error) {
            threw = error.code() == ili2db::ErrorCode::GeometryError;
        }
        TEST_CHECK(context, threw);
    }

    return ili2db::test::exitCode(context);
}
