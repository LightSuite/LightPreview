#include "windows.h"
#include <DirectXPackedVector.h>
#include <charconv>

namespace lp {
namespace {
using Bytes = std::string_view;
float parameter(Bytes xmp, Bytes name, float fallback) {
    auto start = xmp.find(name);
    if (start == Bytes::npos) return fallback;
    xmp.remove_prefix(start + name.size());
    if (xmp.size() < 3 || xmp[0] != '=' || (xmp[1] != '"' && xmp[1] != '\'')) return NAN;
    auto end = xmp.find(xmp[1], 2);
    if (end == Bytes::npos || end > 32) return NAN;
    float value{};
    auto r = std::from_chars(xmp.data() + 2, xmp.data() + end, value);
    return r.ec == std::errc() && r.ptr == xmp.data() + end ? value : NAN;
}
struct Pixels {
    Gdiplus::Bitmap& image;
    Gdiplus::BitmapData data{};
    bool lock() {
        Gdiplus::Rect area(0, 0, image.GetWidth(), image.GetHeight());
        return image.LockBits(&area, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &data) == Gdiplus::Ok;
    }
    const BYTE* row(int y) const { return static_cast<const BYTE*>(data.Scan0) + y * data.Stride; }
    ~Pixels() {
        if (data.Scan0) image.UnlockBits(&data);
    }
};
} // namespace

// JPEG gain map with SDR base and scalar Adobe hdrgm XMP parameters. The
// first image remains the SDR fallback for unsupported metadata or displays.
void decodeGainMap(IStream* stream, Gdiplus::Bitmap& base, Content& result) {
    char header[32768];
    ULONG n{};
    if (FAILED(stream->Seek({}, STREAM_SEEK_SET, nullptr)) || FAILED(stream->Read(header, sizeof header, &n)) ||
        Bytes(header, n).find("hdrgm:Version") == Bytes::npos)
        return;
    STATSTG stat{};
    if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || stat.cbSize.QuadPart > 48 * 1024 * 1024 ||
        stat.cbSize.QuadPart < n)
        return;
    std::string jpeg(stat.cbSize.LowPart, '\0');
    memcpy(jpeg.data(), header, n);
    DWORD rest = DWORD(jpeg.size() - n);
    ULONG read{};
    if (rest && (FAILED(stream->Read(jpeg.data() + n, rest, &read)) || read != rest)) return;
    Bytes bytes(jpeg);
    auto marker = bytes.rfind("hdrgm:GainMapMax");
    if (marker == Bytes::npos) return;
    size_t offset = bytes.rfind("\xff\xd8\xff", marker);
    if (!offset || offset == Bytes::npos || marker - offset > 65535 ||
        bytes.substr(0, offset).rfind("\xff\xd9") == Bytes::npos)
        return;
    bytes.remove_prefix(offset);
    auto meta = bytes.substr(0, 65536);
    if (meta.find("hdrgm:BaseRenditionIsHDR=\"True\"") != Bytes::npos) return;
    float high = parameter(meta, "hdrgm:GainMapMax", 1), low = parameter(meta, "hdrgm:GainMapMin", 0);
    float gamma = parameter(meta, "hdrgm:Gamma", 1), sdr = parameter(meta, "hdrgm:OffsetSDR", 1.f / 64),
          hdr = parameter(meta, "hdrgm:OffsetHDR", 1.f / 64);
    if (!(low >= -12 && low < high && high <= 12 && gamma >= .05f && gamma <= 16 && sdr >= 0 && sdr <= 1 &&
          hdr >= 0 && hdr <= 1))
        return;
    ComPtr<IStream> encoded;
    encoded.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), UINT(bytes.size())));
    if (!encoded) return;
    Content aux;
    auto gain = decodeStream(encoded.Get(), aux, 0, 2048);
    if (!gain) return;
    int w = base.GetWidth(), h = base.GetHeight(), mw = gain->GetWidth(), mh = gain->GetHeight();
    if (std::abs(float(mw) * h / (float(mh) * w) - 1.f) > .05f) return;
    Pixels src{base}, map{*gain};
    if (!src.lock() || !map.lock()) return;
    float linear[256], factor[256];
    for (int i = 0; i < 256; ++i) {
        float t = i / 255.f;
        linear[i] = (t <= .04045f ? t / 12.92f : std::pow((t + .055f) / 1.055f, 2.4f)) + sdr;
        factor[i] = std::exp2(low + (high - low) * std::pow(t, 1.f / gamma));
    }
    std::vector<USHORT> data(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        auto rgb = src.row(y);
        auto dest = data.data() + size_t(y) * w * 4;
        float v = std::clamp((y + .5f) * mh / h - .5f, 0.f, float(mh - 1));
        auto a = map.row(int(v)), b = map.row(std::min(int(v) + 1, mh - 1));
        float fy = v - int(v);
        for (int x = 0; x < w; ++x) {
            float u = std::clamp((x + .5f) * mw / w - .5f, 0.f, float(mw - 1)), fx = u - int(u);
            for (int c = 0; c < 3; ++c) {
                int i = int(u) * 4 + 2 - c, j = std::min(int(u) + 1, mw - 1) * 4 + 2 - c;
                float p = a[i] + fx * (a[j] - a[i]), q = b[i] + fx * (b[j] - b[i]);
                float value =
                    linear[rgb[4 * x + 2 - c]] * factor[std::clamp(int(p + fy * (q - p) + .5f), 0, 255)] - hdr;
                dest[4 * x + c] = DirectX::PackedVector::XMConvertFloatToHalf(std::max(0.f, value));
            }
            dest[4 * x + 3] = 0x3c00;
        }
    }
    result.linear = std::move(data);
}
} // namespace lp
