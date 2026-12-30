#include "../core/subject.h"
#include "../core/color.h"
#include "reading.h"
#include <wincodec.h>
#include <d2d1_3.h>
#include <d2d1helper.h>

namespace lp {
// Color-correct in the decoder's buffer. Large tagged frames can borrow
// two Windows workers for disjoint stripes, without extra pixel buffers.
template <int step>
static void correctColor(const RgbProfile& color, const Gdiplus::BitmapData& data, UINT w, UINT h) {
    auto p = static_cast<BYTE*>(data.Scan0);
    if (uint64_t(w) * h >= 1024 * 1024 && h >= 3 && GetActiveProcessorCount(ALL_PROCESSOR_GROUPS) >= 6) {
        struct Work {
            const RgbProfile& color;
            BYTE* pixels;
            int stride;
            UINT width, rows;
            LONG next{};
        } work{color, p, data.Stride, w, h / 3};
        auto callback = [](PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) {
            auto& job = *static_cast<Work*>(context);
            auto y = ptrdiff_t(InterlockedIncrement(&job.next) - 1) * job.rows;
            job.color.template apply<step>(job.pixels + y * job.stride, job.stride, job.width, job.rows);
        };
        if (auto pool = CreateThreadpoolWork(callback, &work, nullptr)) {
            SubmitThreadpoolWork(pool);
            SubmitThreadpoolWork(pool);
            auto y = work.rows * 2;
            color.apply<step>(p + ptrdiff_t(y) * data.Stride, data.Stride, w, h - y);
            WaitForThreadpoolWorkCallbacks(pool, FALSE);
            CloseThreadpoolWork(pool);
            return;
        }
    }
    color.apply<step>(p, data.Stride, w, h);
}
static Bitmap pixels(IWICBitmapSource* from, UINT w, UINT h, const RgbProfile* color = nullptr) {
    auto image = std::make_unique<Gdiplus::Bitmap>(w, h, PixelFormat32bppPARGB);
    Gdiplus::BitmapData data{};
    Gdiplus::Rect box(0, 0, w, h);
    if (image->LockBits(&box, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB, &data) != Gdiplus::Ok)
        return {};
    auto hr = from->CopyPixels(nullptr, data.Stride, h * data.Stride, static_cast<BYTE*>(data.Scan0));
    if (color && SUCCEEDED(hr)) correctColor<4>(*color, data, w, h);
    image->UnlockBits(&data);
    if (FAILED(hr)) return {};
    return image;
}

// Request a reduced JPEG directly from WIC. Avoid a full-size intermediate
// bitmap and a second resize when the decoder supports native scaling.
static Bitmap scaledJpeg(IWICBitmapFrameDecode* frame, Extent target, const RgbProfile* color) {
    ComPtr<IWICBitmapSourceTransform> transform;
    if (FAILED(frame->QueryInterface(IID_PPV_ARGS(&transform)))) return {};
    UINT w = target.w, h = target.h;
    GUID format = GUID_WICPixelFormat24bppBGR;
    if (FAILED(transform->GetClosestSize(&w, &h)) || w != target.w || h != target.h ||
        FAILED(transform->GetClosestPixelFormat(&format)) || format != GUID_WICPixelFormat24bppBGR)
        return {};
    auto image = std::make_unique<Gdiplus::Bitmap>(w, h, PixelFormat24bppRGB);
    Gdiplus::BitmapData data{};
    Gdiplus::Rect box(0, 0, w, h);
    if (image->LockBits(&box, Gdiplus::ImageLockModeWrite, PixelFormat24bppRGB, &data) != Gdiplus::Ok)
        return {};
    auto hr = transform->CopyPixels(nullptr, w, h, &format, WICBitmapTransformRotate0, data.Stride,
                                    h * data.Stride, static_cast<BYTE*>(data.Scan0));
    if (color && SUCCEEDED(hr)) correctColor<3>(*color, data, w, h);
    image->UnlockBits(&data);
    if (FAILED(hr)) return {};
    return image;
}

static unsigned orientation(IWICBitmapFrameDecode* frame) {
    ComPtr<IWICMetadataQueryReader> meta;
    if (SUCCEEDED(frame->GetMetadataQueryReader(&meta))) {
        for (auto key : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"}) {
            PROPVARIANT v{};
            if (SUCCEEDED(meta->GetMetadataByName(key, &v))) {
                unsigned value = v.vt == VT_UI2 ? v.uiVal : 1;
                PropVariantClear(&v);
                if (value >= 1 && value <= 8) return value;
            }
        }
    }
    return 1;
}

// WIC clips before EXIF orientation. Invert the display transform first.
static WICRect rawRegion(Box b, unsigned direction, UINT w, UINT h) {
    if (direction >= 5) b = {b.t, b.l, b.b, b.r};
    if (direction == 2 || direction == 3 || direction == 7 || direction == 8) b = {1 - b.r, b.t, 1 - b.l, b.b};
    if (direction == 3 || direction == 4 || direction == 6 || direction == 7) b = {b.l, 1 - b.b, b.r, 1 - b.t};
    auto x = std::clamp(int(std::lround(b.l * w)), 0, int(w) - 1);
    auto y = std::clamp(int(std::lround(b.t * h)), 0, int(h) - 1);
    return {x, y, std::clamp(int(std::lround(b.r * w)), x + 1, int(w)) - x,
            std::clamp(int(std::lround(b.b * h)), y + 1, int(h)) - y};
}
static bool validRegion(const Task& task) {
    auto b = task.source;
    return task.w && task.h && task.w <= maxSide && task.h <= maxSide &&
           uint64_t(task.w) * task.h <= maxDetailPixels && b.l >= 0 && b.l < b.r && b.r <= 1 && b.t >= 0 &&
           b.t < b.b && b.b <= 1;
}

// The gain-map check already reads the start of the JPEG. Recognize a
// single complete APP2 profile there, avoiding a second metadata decoder.
// Incomplete headers, multipart profiles and EXIF-only files use WIC.
static bool jpegColor(std::string_view data, std::unique_ptr<RgbProfile>& color) {
    if (data.substr(0, 2) != "\xff\xd8") return false;
    data.remove_prefix(2);
    bool exif = false;
    while (data.size() >= 4 && uint8_t(data[0]) == 0xff) {
        auto marker = uint8_t(data[1]);
        if (marker == 0xda) return !exif;
        size_t length = (uint8_t(data[2]) << 8) | uint8_t(data[3]);
        if (length < 2 || length > data.size() - 2) return false;
        auto segment = data.substr(4, length - 2);
        if (marker == 0xe1 && segment.substr(0, 4) == "Exif") exif = true;
        if (marker == 0xe2 && segment.substr(0, 11) == "ICC_PROFILE") {
            if (segment.substr(11, 3) != std::string_view("\0\1\1", 3)) return false;
            auto matrix = std::make_unique<RgbProfile>();
            if (!matrix->init(segment.substr(14))) return false;
            if (!matrix->identity) color = std::move(matrix);
            return true;
        }
        data.remove_prefix(length + 2);
    }
    return false;
}
// Read profiles through WIC. Untagged images and EXIF sRGB
// stay on the ordinary decoder path and never create a color transform.
static ComPtr<IWICColorContext> colorProfile(IWICImagingFactory* factory, IWICBitmapFrameDecode* frame) {
    UINT count{};
    if (FAILED(frame->GetColorContexts(0, nullptr, &count)) || !count) return {};
    ComPtr<IWICColorContext> context;
    if (FAILED(factory->CreateColorContext(&context))) return {};
    auto ptr = context.Get();
    if (FAILED(frame->GetColorContexts(1, &ptr, &count))) return {};
    WICColorContextType type{};
    if (FAILED(context->GetType(&type))) return {};
    UINT size{};
    if (type == WICColorContextProfile && SUCCEEDED(context->GetProfileBytes(0, nullptr, &size)) &&
        size >= 128 && size <= 4 * 1024 * 1024)
        return context;
    if (type == WICColorContextExifColorSpace && SUCCEEDED(context->GetExifColorSpace(&size)) && size == 2)
        return context;
    return {};
}

static Bitmap colorPixels(IWICImagingFactory* factory, IWICBitmapSource* source, IWICColorContext* profile,
                          Extent size) {
    ComPtr<IWICColorContext> srgb;
    ComPtr<IWICColorTransform> transform;
    ComPtr<IWICBitmapSource> converted;
    if (FAILED(factory->CreateColorContext(&srgb)) || FAILED(srgb->InitializeFromExifColorSpace(1)) ||
        FAILED(factory->CreateColorTransformer(&transform)) ||
        FAILED(transform->Initialize(source, profile, srgb.Get(), GUID_WICPixelFormat32bppBGRA)) ||
        FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, transform.Get(), &converted)))
        return {};
    return pixels(converted.Get(), size.w, size.h);
}

Bitmap decodeStream(IStream* stream, Content& result, unsigned page, unsigned side, Extent viewport,
                    const Task* region) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(page, &frame)))
        return {};
    GUID container{};
    decoder->GetContainerFormat(&container);
    if (container == GUID_ContainerFormatTiff) decoder->GetFrameCount(&result.pages);
    UINT w{}, h{};
    if (FAILED(frame->GetSize(&w, &h)) || !w || !h || w > 200000 || h > 200000 || uint64_t(w) * h > 300000000)
        return {};
    auto direction = orientation(frame.Get());
    auto size = bounded(w, h, side);
    result.width = w;
    result.height = h;
    bool jpeg = container == GUID_ContainerFormatJpeg;
    bool view = !region && viewport.w && viewport.h && side == maxSide;
    bool oversized = size.w != w || size.h != h;
    result.reduced = !region && oversized;
    WICPixelFormatGUID pf{};
    frame->GetPixelFormat(&pf);
    std::unique_ptr<RgbProfile> color;
    bool gainMap = false, knownColor = false;
    if (jpeg && side == maxSide) {
        char header[32768];
        ULONG n{};
        // The JPEG codec continues reading at its buffered offset, even for a clip.
        ULARGE_INTEGER position{};
        if (SUCCEEDED(stream->Seek({}, STREAM_SEEK_CUR, &position)) &&
            SUCCEEDED(stream->Seek({}, STREAM_SEEK_SET, nullptr))) {
            auto read = stream->Read(header, sizeof header, &n);
            LARGE_INTEGER resume{};
            resume.QuadPart = position.QuadPart;
            if (FAILED(stream->Seek(resume, STREAM_SEEK_SET, nullptr))) return {};
            if (SUCCEEDED(read)) {
                std::string_view bytes(header, n);
                gainMap = bytes.find("hdrgm:Version") != std::string_view::npos;
                if (!gainMap && pf == GUID_WICPixelFormat24bppBGR) knownColor = jpegColor(bytes, color);
            }
        }
    }
    bool floating = pf == GUID_WICPixelFormat128bppRGBAFloat || pf == GUID_WICPixelFormat128bppPRGBAFloat ||
                    pf == GUID_WICPixelFormat96bppRGBFloat || pf == GUID_WICPixelFormat64bppRGBAHalf ||
                    pf == GUID_WICPixelFormat64bppPRGBAHalf || pf == GUID_WICPixelFormat48bppRGBHalf ||
                    pf == GUID_WICPixelFormat64bppRGBHalf;
    ComPtr<IWICColorContext> profile;
    if (!knownColor && !gainMap && !floating && side == maxSide)
        profile = colorProfile(factory.Get(), frame.Get());
    if (profile && (pf == GUID_WICPixelFormat24bppBGR || pf == GUID_WICPixelFormat24bppRGB ||
                    pf == GUID_WICPixelFormat32bppBGRA || pf == GUID_WICPixelFormat32bppRGBA)) {
        UINT n{};
        if (SUCCEEDED(profile->GetProfileBytes(0, nullptr, &n)) && n >= 132 && n <= 65536) {
            std::string bytes(n, '\0');
            auto matrix = std::make_unique<RgbProfile>();
            if (SUCCEEDED(profile->GetProfileBytes(n, reinterpret_cast<BYTE*>(bytes.data()), &n)) &&
                matrix->init(bytes)) {
                if (!matrix->identity) color = std::move(matrix);
                profile.Reset();
            }
        }
    }
    ComPtr<IWICBitmapSource> source = frame;
    if (region) {
        if (!validRegion(*region)) return {};
        auto rect = rawRegion(region->source, direction, w, h);
        ComPtr<IWICBitmapClipper> clip;
        if (FAILED(factory->CreateBitmapClipper(&clip)) || FAILED(clip->Initialize(frame.Get(), &rect)))
            return {};
        source = clip;
        w = rect.Width;
        h = rect.Height;
        size = {region->w, region->h};
        if (direction >= 5) std::swap(size.w, size.h);
    } else if (view && !floating && !gainMap) {
        if (direction >= 5) std::swap(viewport.w, viewport.h);
        if (oversized) {
            // Reserve detail for the visible area. Edits still reopen at the normal export limit.
            double fit = std::min(double(viewport.w) / w, double(viewport.h) / h);
            auto limit = std::max(1u, unsigned(std::ceil(std::max(w, h) * std::min(1., fit * 1.25))));
            size = bounded(w, h, std::min(limit, 4096u));
            result.previewOnly = true;
        }
        if (jpeg && (oversized || direction == 1)) {
            for (unsigned d = oversized ? 8u : 4u; d >= 2; d /= 2) {
                if (w / d < viewport.w && h / d < viewport.h) continue;
                Extent candidate{(w + d - 1) / d, (h + d - 1) / d};
                if (std::max(candidate.w, candidate.h) > maxSide ||
                    uint64_t(candidate.w) * candidate.h > (oversized ? 2 * maxDetailPixels : maxPixels))
                    break;
                size = candidate;
                result.previewOnly = true;
                if (direction == 1 && !profile) {
                    if (auto decoded = scaledJpeg(frame.Get(), size, color.get())) return decoded;
                }
                break;
            }
        }
    }
    if (size.w != w || size.h != h) {
        ComPtr<IWICBitmapScaler> scaler;
        auto filter =
            size.w > w || size.h > h ? WICBitmapInterpolationModeCubic : WICBitmapInterpolationModeFant;
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(source.Get(), size.w, size.h, filter)))
            return {};
        source = scaler;
    }
    Bitmap bitmap;
    if (profile) bitmap = colorPixels(factory.Get(), source.Get(), profile.Get(), size);
    if (!bitmap) {
        ComPtr<IWICBitmapSource> converted;
        auto format = color ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat32bppPBGRA;
        if (FAILED(WICConvertBitmapSource(format, source.Get(), &converted))) return {};
        bitmap = pixels(converted.Get(), size.w, size.h, color.get());
    }
    if (bitmap && !region && side == maxSide && !result.previewOnly && direction == 1 &&
        size_t(size.w) * size.h <= 12 * 1024 * 1024) {
        if (gainMap) decodeGainMap(stream, *bitmap, result);
        if (floating) {
            ComPtr<IWICBitmapSource> hdr;
            if (SUCCEEDED(WICConvertBitmapSource(GUID_WICPixelFormat64bppPRGBAHalf, source.Get(), &hdr))) {
                std::vector<USHORT> data(size_t(size.w) * size.h * 4);
                if (SUCCEEDED(hdr->CopyPixels(nullptr, size.w * 8, size.w * size.h * 8,
                                              reinterpret_cast<BYTE*>(data.data())))) {
                    // Keep the high-precision copy only for actual highlights.
                    for (size_t i = 0; i < data.size(); ++i) {
                        if (i % 4 != 3 && data[i] > 0x3c00 && data[i] < 0x7c00) {
                            result.linear = std::move(data);
                            break;
                        }
                    }
                }
            }
        }
    }
    if (bitmap && direction > 1) {
        using namespace Gdiplus;
        const RotateFlipType transforms[]{RotateNoneFlipNone, RotateNoneFlipX,  Rotate180FlipNone,
                                          RotateNoneFlipY,    Rotate90FlipX,    Rotate90FlipNone,
                                          Rotate270FlipX,     Rotate270FlipNone};
        bitmap->RotateFlip(transforms[direction - 1]);
        if (direction >= 5) std::swap(result.width, result.height);
    }
    return bitmap;
}

Bitmap renderSvg(const Request& request, Content& result, unsigned side) {
    const auto& path = request.path;
    auto region = request.task.get();
    if (region && !validRegion(*region)) return {};
    ComPtr<IStream> stream;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> target;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1RenderTarget> surface;
    ComPtr<ID2D1DeviceContext5> context;
    ComPtr<ID2D1SvgDocument> document;
    if (FAILED(SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr,
                                      &stream)) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())))
        return {};
    auto create = [&](UINT w, UINT h) {
        context.Reset();
        surface.Reset();
        target.Reset();
        return SUCCEEDED(
                   wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &target)) &&
               SUCCEEDED(factory->CreateWicBitmapRenderTarget(target.Get(), D2D1::RenderTargetProperties(),
                                                              &surface)) &&
               SUCCEEDED(surface.As(&context));
    };
    if (!create(1, 1) || FAILED(context->CreateSvgDocument(stream.Get(), {800.f, 600.f}, &document))) return {};
    ComPtr<ID2D1SvgElement> root;
    document->GetRoot(&root);
    if (!root) return {};
    D2D1_SVG_VIEWBOX box{};
    if (FAILED(root->GetAttributeValue(L"viewBox", D2D1_SVG_ATTRIBUTE_POD_TYPE_VIEWBOX, &box, sizeof(box))) ||
        box.width <= 0 || box.height <= 0) {
        box = {0, 0, 800, 600};
        root->GetAttributeValue(L"width", &box.width);
        root->GetAttributeValue(L"height", &box.height);
    }
    if (!(box.width >= .01f && box.width <= 200000 && box.height >= .01f && box.height <= 200000)) return {};
    float scale = float(std::min(side, 2048u)) / std::max(box.width, box.height);
    auto w = std::max(1u, unsigned(box.width * scale));
    auto h = std::max(1u, unsigned(box.height * scale));
    result.width = w;
    result.height = h;
    Box area{0, 0, 1, 1};
    if (region) {
        area = region->source;
        w = region->w;
        h = region->h;
    } else if (request.viewport.w && request.viewport.h) {
        double fit = std::min(double(request.viewport.w) / w, double(request.viewport.h) / h);
        fit = std::min(fit, std::sqrt(double(maxDetailPixels) / (double(w) * h)));
        w = std::max(1u, unsigned(std::lround(w * fit)));
        h = std::max(1u, unsigned(std::lround(h * fit)));
        result.previewOnly = w != result.width || h != result.height;
    }
    document.Reset();
    if (!create(w, h) || FAILED(stream->Seek({}, STREAM_SEEK_SET, nullptr)) ||
        FAILED(context->CreateSvgDocument(stream.Get(), {box.width, box.height}, &document)))
        return {};
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.f));
    float sx = w / (area.r - area.l), sy = h / (area.b - area.t);
    context->SetTransform(D2D1::Matrix3x2F(sx / box.width, 0, 0, sy / box.height, -area.l * sx, -area.t * sy));
    context->DrawSvgDocument(document.Get());
    if (FAILED(context->EndDraw())) return {};
    return pixels(target.Get(), w, h);
}

static bool pngStream(Gdiplus::Bitmap& image, IStream* stream) {
    // GDI+ PNG encoder.
    constexpr CLSID png{0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e}};
    return image.Save(stream, &png) == Gdiplus::Ok;
}
bool savePng(Gdiplus::Bitmap& image, const Path& path) {
    ComPtr<IStream> stream;
    if (FAILED(SHCreateStreamOnFileEx(path.c_str(), STGM_WRITE | STGM_SHARE_EXCLUSIVE | STGM_FAILIFTHERE,
                                      FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &stream)))
        return false;
    if (pngStream(image, stream.Get()) && SUCCEEDED(stream->Commit(STGC_DEFAULT))) return true;
    stream.Reset();
    DeleteFileW(path.c_str());
    return false;
}

bool selectSubject(Gdiplus::Bitmap& image, unsigned x, unsigned y) {
    Gdiplus::Rect rect(0, 0, image.GetWidth(), image.GetHeight());
    Gdiplus::BitmapData data{};
    if (image.LockBits(&rect, Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB,
                       &data) != Gdiplus::Ok)
        return false;
    bool ok = false;
    try {
        ok = data.Stride > 0 &&
             isolate(static_cast<DWORD*>(data.Scan0), rect.Width, rect.Height, data.Stride / 4, x, y);
    } catch (...) {
    }
    image.UnlockBits(&data);
    return ok;
}

bool copyBitmap(Gdiplus::Bitmap& image, HWND owner) {
    UINT w = image.GetWidth(), h = image.GetHeight();
    if (!w || !h || uint64_t(w) * h > maxPixels) return false;
    auto handle = GlobalAlloc(GHND, sizeof(BITMAPV5HEADER) + size_t(w) * h * 4);
    auto header = static_cast<BITMAPV5HEADER*>(GlobalLock(handle));
    if (!header) {
        GlobalFree(handle);
        return false;
    }
    header->bV5Size = sizeof(*header);
    header->bV5Width = w;
    header->bV5Height = -LONG(h);
    header->bV5Planes = 1;
    header->bV5BitCount = 32;
    header->bV5Compression = BI_BITFIELDS;
    header->bV5CSType = LCS_sRGB;
    header->bV5RedMask = 0xff0000;
    header->bV5GreenMask = 0xff00;
    header->bV5BlueMask = 0xff;
    header->bV5AlphaMask = 0xff000000;
    auto dest = reinterpret_cast<DWORD*>(header + 1);
    Gdiplus::BitmapData data{};
    Gdiplus::Rect rect(0, 0, w, h);
    bool ok = image.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) == Gdiplus::Ok;
    if (ok) {
        for (UINT y = 0; y < h; ++y)
            memcpy(dest + y * w, static_cast<BYTE*>(data.Scan0) + ptrdiff_t(y) * data.Stride, size_t(w) * 4);
        image.UnlockBits(&data);
    }
    ComPtr<IStream> png;
    if (ok && SUCCEEDED(CreateStreamOnHGlobal(nullptr, FALSE, &png))) {
        Gdiplus::Bitmap copy(w, h, w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(dest));
        ok = pngStream(copy, png.Get());
    }
    HGLOBAL encoded{};
    if (png) GetHGlobalFromStream(png.Get(), &encoded);
    png.Reset();
    GlobalUnlock(handle);
    if (ok && OpenClipboard(owner)) {
        EmptyClipboard();
        if (encoded && SetClipboardData(RegisterClipboardFormatW(L"PNG"), encoded)) encoded = nullptr;
        if (SetClipboardData(CF_DIBV5, handle)) handle = nullptr;
        CloseClipboard();
    }
    if (encoded) GlobalFree(encoded);
    if (handle) GlobalFree(handle);
    return !handle;
}
} // namespace lp
