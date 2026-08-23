#include "ili2db/gpkg/GeoPackageGeometryCodec.h"

#include "ili2db/core/Error.h"

#include <cstring>
#include <string>
#include <utility>

namespace ili2db {
namespace gpkg {

namespace {

[[noreturn]] void geometryError(const std::string& message) {
    ErrorContext context;
    throw Ili2dbError(ErrorCode::GeometryError, message,
                      std::move(context));
}

constexpr std::uint8_t kMagic0 = 'G';
constexpr std::uint8_t kMagic1 = 'P';
constexpr std::uint8_t kVersion = 0;

constexpr std::uint8_t kFlagByteOrder = 0x01;

int envelopeComponentCount(std::uint8_t flags) {
    // envelope indicator value = bits 1-4 as a 4-bit value
    const std::uint8_t indicator = (flags >> 1) & 0x0f;
    switch (indicator) {
    case 0:
        return 0;
    case 1:
        return 4;  // minx maxx miny maxy
    case 2:
        return 6;  // + minz maxz
    case 3:
        return 6;  // + minm maxm
    case 4:
        return 8;  // + minz maxz minm maxm
    default:
        geometryError("invalid GeoPackage envelope indicator " +
                      std::to_string(indicator));
    }
}

void appendInt32(Bytes& out, std::int32_t value, bool littleEndian) {
    const std::uint32_t bits = static_cast<std::uint32_t>(value);
    if (littleEndian) {
        for (int shift = 0; shift < 32; shift += 8) {
            out.push_back(static_cast<std::uint8_t>((bits >> shift) & 0xffU));
        }
    } else {
        for (int shift = 24; shift >= 0; shift -= 8) {
            out.push_back(static_cast<std::uint8_t>((bits >> shift) & 0xffU));
        }
    }
}

void appendDouble(Bytes& out, double value, bool littleEndian) {
    std::uint64_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "double is 8 bytes");
    std::memcpy(&bits, &value, sizeof(bits));
    if (littleEndian) {
        for (int shift = 0; shift < 64; shift += 8) {
            out.push_back(static_cast<std::uint8_t>((bits >> shift) & 0xffU));
        }
    } else {
        for (int shift = 56; shift >= 0; shift -= 8) {
            out.push_back(static_cast<std::uint8_t>((bits >> shift) & 0xffU));
        }
    }
}

class Reader final {
public:
    Reader(const Bytes& bytes, bool littleEndian)
        : bytes_(bytes), littleEndian_(littleEndian) {
        offset_ = 4;  // skip magic (2) + version (1) + flags (1)
    }

    std::int32_t readInt32() {
        require(4);
        std::uint32_t bits = 0;
        if (littleEndian_) {
            for (int i = 0; i < 4; ++i) {
                bits |= static_cast<std::uint32_t>(bytes_[offset_ + i])
                        << (8 * i);
            }
        } else {
            for (int i = 0; i < 4; ++i) {
                bits |= static_cast<std::uint32_t>(bytes_[offset_ + i])
                        << (8 * (3 - i));
            }
        }
        offset_ += 4;
        return static_cast<std::int32_t>(bits);
    }

    double readDouble() {
        require(8);
        std::uint64_t bits = 0;
        if (littleEndian_) {
            for (int i = 0; i < 8; ++i) {
                bits |= static_cast<std::uint64_t>(bytes_[offset_ + i])
                        << (8 * i);
            }
        } else {
            for (int i = 0; i < 8; ++i) {
                bits |= static_cast<std::uint64_t>(bytes_[offset_ + i])
                        << (8 * (7 - i));
            }
        }
        offset_ += 8;
        double value = 0;
        static_assert(sizeof(bits) == sizeof(value), "double is 8 bytes");
        std::memcpy(&value, &bits, sizeof(bits));
        return value;
    }

    Bytes rest() {
        return Bytes(bytes_.begin() + static_cast<std::ptrdiff_t>(offset_),
                     bytes_.end());
    }

private:
    void require(std::size_t count) {
        if (offset_ + count > bytes_.size()) {
            geometryError("truncated GeoPackage geometry blob");
        }
    }

    const Bytes& bytes_;
    bool littleEndian_ = true;
    std::size_t offset_ = 0;
};

} // namespace

Bytes GeoPackageGeometryCodec::encode(const Bytes& wkb, std::int32_t srsId,
                                      const Envelope* envelope) const {
    if (wkb.empty()) {
        geometryError("cannot encode empty WKB");
    }
    const bool littleEndian = wkb[0] == 1U;
    if (wkb[0] != 0U && wkb[0] != 1U) {
        geometryError("WKB has an invalid byte order mark");
    }

    Bytes out;
    out.reserve(8 + wkb.size() + (envelope ? 32 : 0));
    out.push_back(kMagic0);
    out.push_back(kMagic1);
    out.push_back(kVersion);

    // Envelope indicator (bits 1-3): 0 empty, 1 XY, 2 XYZ, 3 XYM, 4 XYZM.
    std::uint8_t indicator = 0;
    if (envelope != nullptr) {
        if (envelope->hasZ() && envelope->hasM()) {
            indicator = 4;
        } else if (envelope->hasZ()) {
            indicator = 2;
        } else if (envelope->hasM()) {
            indicator = 3;
        } else {
            indicator = 1;
        }
    }
    const std::uint8_t flags =
        static_cast<std::uint8_t>(indicator << 1) |
        (littleEndian ? kFlagByteOrder : 0);
    out.push_back(flags);

    appendInt32(out, srsId, littleEndian);

    if (envelope != nullptr) {
        appendDouble(out, envelope->minX, littleEndian);
        appendDouble(out, envelope->maxX, littleEndian);
        appendDouble(out, envelope->minY, littleEndian);
        appendDouble(out, envelope->maxY, littleEndian);
        if (envelope->hasZ()) {
            appendDouble(out, *envelope->minZ, littleEndian);
            appendDouble(out, *envelope->maxZ, littleEndian);
        }
        if (envelope->hasM()) {
            appendDouble(out, *envelope->minM, littleEndian);
            appendDouble(out, *envelope->maxM, littleEndian);
        }
    }

    out.insert(out.end(), wkb.begin(), wkb.end());
    return out;
}

DecodedGeoPackageGeometry GeoPackageGeometryCodec::decode(
    const Bytes& blob) const {
    if (blob.size() < 8) {
        geometryError("GeoPackage geometry blob too short");
    }
    if (blob[0] != kMagic0 || blob[1] != kMagic1) {
        geometryError("GeoPackage magic bytes missing");
    }
    if (blob[2] != kVersion) {
        geometryError("unsupported GeoPackage binary version " +
                      std::to_string(blob[2]));
    }
    const std::uint8_t flags = blob[3];
    const bool littleEndian = (flags & kFlagByteOrder) != 0;
    const int componentCount = envelopeComponentCount(flags);

    Reader reader(blob, littleEndian);
    DecodedGeoPackageGeometry result;
    result.littleEndian = littleEndian;
    result.srsId = reader.readInt32();

    if (componentCount == 0) {
        result.empty = true;
        result.wkb = reader.rest();
        return result;
    }
    result.empty = false;
    Envelope envelope;
    envelope.minX = reader.readDouble();
    envelope.maxX = reader.readDouble();
    envelope.minY = reader.readDouble();
    envelope.maxY = reader.readDouble();
    const std::uint8_t indicator = (flags >> 1) & 0x07;
    if (componentCount >= 6 && (indicator == 2 || indicator == 4)) {
        envelope.minZ = reader.readDouble();
        envelope.maxZ = reader.readDouble();
    }
    if (componentCount == 8 || (componentCount == 6 && indicator == 3)) {
        envelope.minM = reader.readDouble();
        envelope.maxM = reader.readDouble();
    }
    result.envelope = envelope;
    result.wkb = reader.rest();
    return result;
}

} // namespace gpkg
} // namespace ili2db
