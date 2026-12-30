#pragma once
#include "preview.h"

namespace lp {
// ICC.1 matrix/TRC display profiles, 8-bit RGB input. Combine the three
// channel curves and D50-to-linear-sRGB matrix into small lookup tables.
// More complex profiles go through the Windows color management service.
class RgbProfile {
    using Bytes = std::string_view;
    static unsigned be16(Bytes data, size_t offset) {
        return (uint8_t(data[offset]) << 8) | uint8_t(data[offset + 1]);
    }
    static unsigned be32(Bytes data, size_t offset) {
        return (be16(data, offset) << 16) | be16(data, offset + 2);
    }
    static double fixed(Bytes data, size_t offset) { return int32_t(be32(data, offset)) / 65536.; }
    static double linear(double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); }
    static constexpr int scale = 16384;
    struct Channel {
        int r, g, b;
    };
    Channel red[256], green[256], blue[256];
    static bool channel(Bytes xyz, Bytes curve, Channel* table, unsigned index, bool& identity) {
        if (xyz.size() != 20 || xyz.substr(0, 4) != "XYZ " || curve.size() < 12) return false;
        double gamma{};
        if (curve.substr(0, 4) == "curv" && be32(curve, 8) == 1 && curve.size() >= 14) {
            gamma = be16(curve, 12) / 256.;
        } else if (curve.substr(0, 4) == "para" && curve.size() >= 16) {
            auto type = be16(curve, 8);
            gamma = fixed(curve, 12);
            if (gamma <= 0) return false;
            if (type == 3 && curve.size() >= 32 && std::abs(gamma - 2.4) < .00002 &&
                std::abs(fixed(curve, 16) - 1 / 1.055) < .00002 &&
                std::abs(fixed(curve, 20) - .055 / 1.055) < .00002 &&
                std::abs(fixed(curve, 24) - 1 / 12.92) < .00002 && std::abs(fixed(curve, 28) - .04045) < .00002)
                gamma = -1;
            else if (type != 0)
                return false;
        }
        if (gamma != -1 && (gamma < .5 || gamma > 4)) return false;
        double x = fixed(xyz, 8), y = fixed(xyz, 12), z = fixed(xyz, 16);
        if (std::abs(x) > 2 || std::abs(y) > 2 || std::abs(z) > 2) return false;
        double r = 3.1338561 * x - 1.6168667 * y - .4906146 * z;
        double g = -.9787684 * x + 1.9161415 * y + .0334540 * z;
        double b = .0719453 * x - .2289914 * y + 1.4052427 * z;
        identity &= gamma == -1 && std::abs(r - (index == 0)) < .0005 && std::abs(g - (index == 1)) < .0005 &&
                    std::abs(b - (index == 2)) < .0005;
        for (int i = 0; i < 256; ++i) {
            double v = scale * (gamma == -1 ? linear(i / 255.) : std::pow(i / 255., gamma));
            table[i] = {int(std::lround(r * v)), int(std::lround(g * v)), int(std::lround(b * v))};
        }
        return true;
    }

    static const uint8_t* transfer() {
        struct Transfer {
            uint8_t value[scale + 1];
            Transfer() {
                int next = 0;
                for (int i = 0; i < 255; ++i) {
                    int end = int(std::ceil(scale * linear((i + .5) / 255.)));
                    while (next < end)
                        value[next++] = uint8_t(i);
                }
                while (next <= scale)
                    value[next++] = 255;
            }
        };
        static const Transfer srgb;
        return srgb.value;
    }

  public:
    bool identity{};
    bool init(Bytes bytes) {
        if (bytes.size() < 132 || be32(bytes, 0) != bytes.size() || bytes.substr(12, 12) != "mntrRGB XYZ " ||
            bytes.substr(36, 4) != "acsp" || (bytes[8] != 2 && bytes[8] != 4))
            return false;
        unsigned count = be32(bytes, 128);
        if (count > (bytes.size() - 132) / 12 || count > 64) return false;
        Bytes xyz[3], curves[3];
        for (unsigned i = 0; i < count; ++i) {
            auto offset = 132 + 12 * i;
            auto tag = bytes.substr(offset, 4);
            if (tag.substr(0, 3) == "A2B" || tag.substr(0, 3) == "D2B") return false;
            auto pos = be32(bytes, offset + 4), len = be32(bytes, offset + 8);
            if (pos < 132 + 12 * count || pos > bytes.size() || len > bytes.size() - pos) return false;
            auto k = Bytes("rgb").find(tag[0]);
            if (k == Bytes::npos) continue;
            if (tag.substr(1) == "XYZ") xyz[k] = bytes.substr(pos, len);
            if (tag.substr(1) == "TRC") curves[k] = bytes.substr(pos, len);
        }
        identity = true;
        return channel(xyz[0], curves[0], red, 0, identity) && channel(xyz[1], curves[1], green, 1, identity) &&
               channel(xyz[2], curves[2], blue, 2, identity);
    }
    // Convert decoder BGR or straight BGRA in place. Preserve alpha for GDI+.
    template <int step> void apply(uint8_t* row, int stride, unsigned w, unsigned h) const {
        const auto srgb = transfer();
        for (unsigned y = 0; y < h; ++y, row += stride) {
            auto p = row;
            for (unsigned x = 0; x < w; ++x, p += step) {
                auto& r = red[p[2]];
                auto& g = green[p[1]];
                auto& b = blue[p[0]];
                p[2] = srgb[std::clamp(r.r + g.r + b.r, 0, scale)];
                p[1] = srgb[std::clamp(r.g + g.g + b.g, 0, scale)];
                p[0] = srgb[std::clamp(r.b + g.b + b.b, 0, scale)];
                if constexpr (step == 4) {
                    if (p[3] != 255)
                        for (int k = 0; k < 3; ++k)
                            p[k] = uint8_t((p[k] * p[3] + 127) / 255);
                }
            }
        }
    }
};
} // namespace lp
