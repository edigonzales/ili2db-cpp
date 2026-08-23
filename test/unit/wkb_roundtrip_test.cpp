// Unit test: lossless arc roundtrip (phase 4 exit requirement).
//
// IOM (with ARC segments) -> curved WKB (IomToWkbConverter, no stroking)
// -> IOM (WkbToIomDecoder) -> curved WKB: byte-identical; the arc control
// points survive exactly. Additionally: iox IOM->WKB (which strokes) fed
// through our decoder yields the same straight endpoints.

#include "ili2db/geometry/Wkb.h"

#include "iox/IomObject.h"
#include "iox/geometry/GeometryDescriptor.h"
#include "iox/geometry/IomGeometryConverter.h"

#include "../support/TestFramework.h"

#include <cmath>
#include <string>

using ili2db::geometry::IomToWkbConverter;
using ili2db::geometry::WkbToIomDecoder;

namespace {

double number(const iox::IomObject& object, std::string_view name) {
    return std::stod(std::string(*object.primitive(name)));
}

/// POLYLINE with two straight segments and one arc:
/// (0,0) -> (1,0) -> ARC ctrl (1.5, 1) end (2,0)
iox::IomObject makeArcPolyline() {
    iox::IomObject polyline(iox::IomName("POLYLINE"));
    iox::IomObject sequence(iox::IomName("sequence"));

    iox::IomObject c1(iox::IomName("COORD"));
    c1.setPrimitive(iox::IomName("C1"), "0");
    c1.setPrimitive(iox::IomName("C2"), "0");
    sequence.appendObject(iox::IomName("segment"), std::move(c1));

    iox::IomObject c2(iox::IomName("COORD"));
    c2.setPrimitive(iox::IomName("C1"), "1");
    c2.setPrimitive(iox::IomName("C2"), "0");
    sequence.appendObject(iox::IomName("segment"), std::move(c2));

    iox::IomObject arc(iox::IomName("ARC"));
    arc.setPrimitive(iox::IomName("A1"), "1.5");
    arc.setPrimitive(iox::IomName("A2"), "1");
    arc.setPrimitive(iox::IomName("C1"), "2");
    arc.setPrimitive(iox::IomName("C2"), "0");
    sequence.appendObject(iox::IomName("segment"), std::move(arc));

    polyline.appendObject(iox::IomName("sequence"), std::move(sequence));
    return polyline;
}

iox::IomObject makeSurfaceWithArcHole() {
    // Shell: square (0,0) (0,4) (4,4) (4,0) (0,0)
    iox::IomObject surface(iox::IomName("SURFACE"));
    iox::IomObject boundary(iox::IomName("boundary"));
    iox::IomObject shell(iox::IomName("POLYLINE"));
    iox::IomObject shellSeq(iox::IomName("sequence"));
    const double shellPoints[5][2] = {{0, 0}, {0, 4}, {4, 4}, {4, 0}, {0, 0}};
    for (const auto& point : shellPoints) {
        iox::IomObject coordinate(iox::IomName("COORD"));
        coordinate.setPrimitive(iox::IomName("C1"), std::to_string(point[0]));
        coordinate.setPrimitive(iox::IomName("C2"), std::to_string(point[1]));
        shellSeq.appendObject(iox::IomName("segment"), std::move(coordinate));
    }
    shell.appendObject(iox::IomName("sequence"), std::move(shellSeq));
    boundary.appendObject(iox::IomName("polyline"), std::move(shell));
    surface.appendObject(iox::IomName("boundary"), std::move(boundary));

    // Hole: arc ring (1,1) -> ARC ctrl (2,2) end (2,1) -> (1,1)
    iox::IomObject interior(iox::IomName("interior"));
    iox::IomObject hole(iox::IomName("POLYLINE"));
    iox::IomObject holeSeq(iox::IomName("sequence"));
    const auto appendCoord = [&](double x, double y) {
        iox::IomObject coordinate(iox::IomName("COORD"));
        coordinate.setPrimitive(iox::IomName("C1"), std::to_string(x));
        coordinate.setPrimitive(iox::IomName("C2"), std::to_string(y));
        holeSeq.appendObject(iox::IomName("segment"), std::move(coordinate));
    };
    appendCoord(1, 1);
    iox::IomObject arc(iox::IomName("ARC"));
    arc.setPrimitive(iox::IomName("A1"), "2");
    arc.setPrimitive(iox::IomName("A2"), "2");
    arc.setPrimitive(iox::IomName("C1"), "2");
    arc.setPrimitive(iox::IomName("C2"), "1");
    holeSeq.appendObject(iox::IomName("segment"), std::move(arc));
    appendCoord(1, 1);
    hole.appendObject(iox::IomName("sequence"), std::move(holeSeq));
    interior.appendObject(iox::IomName("polyline"), std::move(hole));
    surface.appendObject(iox::IomName("interior"), std::move(interior));
    return surface;
}

} // namespace

int main() {
    ili2db::test::TestContext context;
    const IomToWkbConverter encoder;
    const WkbToIomDecoder decoder;

    // -- straight polyline roundtrip --------------------------------------
    {
        iox::IomObject polyline(iox::IomName("POLYLINE"));
        iox::IomObject sequence(iox::IomName("sequence"));
        const double points[3][2] = {{0, 0}, {1, 1}, {2, 0}};
        for (const auto& point : points) {
            iox::IomObject coordinate(iox::IomName("COORD"));
            coordinate.setPrimitive(iox::IomName("C1"),
                                    std::to_string(point[0]));
            coordinate.setPrimitive(iox::IomName("C2"),
                                    std::to_string(point[1]));
            sequence.appendObject(iox::IomName("segment"),
                                  std::move(coordinate));
        }
        polyline.appendObject(iox::IomName("sequence"), std::move(sequence));

        const auto first = encoder.toWkb(polyline, 2);
        TEST_CHECK(context, !first.hasCurves);
        const auto decoded = decoder.decode(first.bytes);
        const auto second = encoder.toWkb(decoded, 2);
        TEST_CHECK(context, first.bytes == second.bytes);
    }

    // -- arc polyline: lossless roundtrip, control point survives ---------
    {
        const auto polyline = makeArcPolyline();
        const auto wkb = encoder.toWkb(polyline, 2);
        TEST_CHECK(context, wkb.hasCurves);
        // CompoundCurve type code 9.
        TEST_CHECK(context, wkb.bytes.size() > 5);
        const std::uint32_t type =
            static_cast<std::uint32_t>(wkb.bytes[1]) |
            (static_cast<std::uint32_t>(wkb.bytes[2]) << 8) |
            (static_cast<std::uint32_t>(wkb.bytes[3]) << 16) |
            (static_cast<std::uint32_t>(wkb.bytes[4]) << 24);
        TEST_CHECK(context, type == 9);

        const auto decoded = decoder.decode(wkb.bytes);
        const auto sequence = decoded.object("sequence");
        TEST_CHECK(context, sequence.has_value());
        TEST_CHECK(context, sequence->valueCount("segment") == 3);
        const auto arc = sequence->object("segment", 2);
        TEST_CHECK(context, arc.has_value());
        if (arc.has_value()) {
            TEST_CHECK_EQ(context, arc->tag().interlisName(),
                          std::string("ARC"));
            TEST_CHECK(context, std::abs(number(*arc, "A1") - 1.5) < 1e-12);
            TEST_CHECK(context, std::abs(number(*arc, "A2") - 1.0) < 1e-12);
            TEST_CHECK(context, std::abs(number(*arc, "C1") - 2.0) < 1e-12);
            TEST_CHECK(context, std::abs(number(*arc, "C2") - 0.0) < 1e-12);
        }

        const auto reencoded = encoder.toWkb(decoded, 2);
        TEST_CHECK(context, wkb.bytes == reencoded.bytes);
    }

    // -- 3D arc roundtrip -------------------------------------------------
    {
        iox::IomObject polyline(iox::IomName("POLYLINE"));
        iox::IomObject sequence(iox::IomName("sequence"));
        iox::IomObject c1(iox::IomName("COORD"));
        c1.setPrimitive(iox::IomName("C1"), "0");
        c1.setPrimitive(iox::IomName("C2"), "0");
        c1.setPrimitive(iox::IomName("C3"), "10");
        sequence.appendObject(iox::IomName("segment"), std::move(c1));
        iox::IomObject arc(iox::IomName("ARC"));
        arc.setPrimitive(iox::IomName("A1"), "1");
        arc.setPrimitive(iox::IomName("A2"), "1");
        arc.setPrimitive(iox::IomName("A3"), "15");
        arc.setPrimitive(iox::IomName("C1"), "2");
        arc.setPrimitive(iox::IomName("C2"), "0");
        arc.setPrimitive(iox::IomName("C3"), "20");
        sequence.appendObject(iox::IomName("segment"), std::move(arc));
        polyline.appendObject(iox::IomName("sequence"), std::move(sequence));

        const auto wkb = encoder.toWkb(polyline, 3);
        // CircularString Z: 3008.
        const std::uint32_t type =
            static_cast<std::uint32_t>(wkb.bytes[1]) |
            (static_cast<std::uint32_t>(wkb.bytes[2]) << 8) |
            (static_cast<std::uint32_t>(wkb.bytes[3]) << 16) |
            (static_cast<std::uint32_t>(wkb.bytes[4]) << 24);
        TEST_CHECK(context, type == 3008);

        const auto decoded = decoder.decode(wkb.bytes);
        const auto decodedSequence = decoded.object("sequence");
        // Leading COORD (arc start) + ARC segment.
        const auto decodedArc = decodedSequence->object("segment", 1);
        TEST_CHECK(context, decodedArc.has_value());
        TEST_CHECK(context,
                   std::abs(number(*decodedArc, "A3") - 15.0) < 1e-12);
        TEST_CHECK(context,
                   std::abs(number(*decodedArc, "C3") - 20.0) < 1e-12);

        const auto reencoded = encoder.toWkb(decoded, 3);
        TEST_CHECK(context, wkb.bytes == reencoded.bytes);
    }

    // -- surface with arc hole ---------------------------------------------
    {
        const auto surface = makeSurfaceWithArcHole();
        const auto wkb = encoder.toWkb(surface, 2);
        TEST_CHECK(context, wkb.hasCurves);
        const auto decoded = decoder.decode(wkb.bytes);
        TEST_CHECK_EQ(context, decoded.tag().interlisName(),
                      std::string("SURFACE"));
        TEST_CHECK(context, decoded.object("boundary").has_value());
        TEST_CHECK(context, decoded.object("interior").has_value());
        const auto reencoded = encoder.toWkb(decoded, 2);
        TEST_CHECK(context, wkb.bytes == reencoded.bytes);
    }

    // -- iox stroked WKB feeds our decoder (interoperability) --------------
    {
        const auto polyline = makeArcPolyline();
        iox::geometry::IomGeometryConverter ioxConverter;
        iox::geometry::GeometryDescriptor descriptor;
        descriptor.kind = iox::geometry::GeometryKind::Polyline;
        descriptor.dimension = 2;
        descriptor.hasStraights = true;
        descriptor.hasArcs = true;
        const auto stroked = ioxConverter.toWkb(polyline, descriptor);
        TEST_CHECK(context, stroked.arcsApproximated);
        const auto decoded = decoder.decode(stroked.wkb);
        TEST_CHECK_EQ(context, decoded.tag().interlisName(),
                      std::string("POLYLINE"));
        // The stroked polyline keeps the straight endpoints.
        const auto sequence = decoded.object("sequence");
        TEST_CHECK(context, sequence.has_value());
        TEST_CHECK(context, sequence->valueCount("segment") >= 3);
        const auto first = sequence->object("segment", 0);
        const auto last = sequence->object(
            "segment", sequence->valueCount("segment") - 1);
        TEST_CHECK(context,
                   std::abs(number(*first, "C1") - 0.0) < 1e-12);
        TEST_CHECK(context,
                   std::abs(number(*last, "C1") - 2.0) < 1e-12);
    }

    return ili2db::test::exitCode(context);
}
