#include "reading.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

namespace lp {
namespace {
constexpr DWORD videoStream = DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD audioStream = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
constexpr double ticks = 10000000.;
struct Foundation {
    HMODULE module = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    bool started = module && SUCCEEDED(MFStartup(MF_VERSION));
    ~Foundation() {
        if (started) MFShutdown();
        if (module) FreeLibrary(module);
    }
};
bool seekReader(IMFSourceReader* reader, double seconds) {
    PROPVARIANT position{};
    position.vt = VT_I8;
    position.hVal.QuadPart = LONGLONG(seconds * ticks);
    return SUCCEEDED(reader->SetCurrentPosition(GUID_NULL, position));
}
struct Locked {
    ComPtr<IMFMediaBuffer> block;
    BYTE* data{};
    DWORD size{};
    bool lock(IMFSample* sample) {
        return SUCCEEDED(sample->ConvertToContiguousBuffer(&block)) &&
               SUCCEEDED(block->Lock(&data, nullptr, &size));
    }
    ~Locked() {
        if (data) block->Unlock();
    }
};
// Copy only a scaled preview. The decoder owns the original surface.
bool movie(IMFSourceReader* reader, Task& task) {
    double at = std::clamp(task.seconds, 0., std::max(0., task.duration - .08));
    if (at > 0 && !seekReader(reader, at)) return false;
    ComPtr<IMFSample> frame;
    for (int n = 0; n < 180 && !task.cancelled; ++n) {
        DWORD flags{};
        LONGLONG stamp{};
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(videoStream, 0, nullptr, &flags, &stamp, &sample)) ||
            flags & MF_SOURCE_READERF_ERROR)
            return false;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!sample) continue;
        frame = std::move(sample);
        LONGLONG length{};
        if (stamp >= LONGLONG(at * ticks) || (SUCCEEDED(frame->GetSampleDuration(&length)) && length > 0 &&
                                              length > LONGLONG(at * ticks) - stamp))
            break;
    }
    // The first decoded sample may renegotiate the stride or frame size.
    ComPtr<IMFMediaType> type;
    GUID subtype{};
    if (!frame || task.cancelled || FAILED(reader->GetCurrentMediaType(videoStream, &type)) ||
        FAILED(type->GetGUID(MF_MT_SUBTYPE, &subtype)))
        return false;
    bool nv12 = subtype == MFVideoFormat_NV12;
    if (!nv12 && subtype != MFVideoFormat_RGB32) return false;
    UINT32 w{}, h{}, stride{};
    if (FAILED(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h)) || !w || !h ||
        uint64_t(w) * h > 10000000 || (nv12 && (w % 2 || h % 2)))
        return false;
    if (FAILED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride))) stride = w * (nv12 ? 1 : 4);
    auto pitch = LONG(stride);
    auto line = UINT64(std::abs(int64_t(pitch)));
    auto bytes = line * (nv12 ? h + h / 2 : h);
    Locked input;
    if (line < w * (nv12 ? 1 : 4) || (nv12 && pitch <= 0) || bytes > 64000000 || !input.lock(frame.Get()) ||
        input.size < bytes)
        return false;
    ComPtr<IMFMediaType> original;
    reader->GetNativeMediaType(videoStream, 0, &original);
    auto info = original ? original.Get() : type.Get();
    // A decoder may expose 368 storage rows for a 360-line picture.
    // Chroma still starts after the padded plane.
    auto chroma = nv12 ? input.data + h * line : nullptr;
    UINT32 visibleW{}, visibleH{};
    if (SUCCEEDED(MFGetAttributeSize(info, MF_MT_FRAME_SIZE, &visibleW, &visibleH)) && visibleW && visibleH &&
        visibleW <= w && visibleH <= h) {
        w = visibleW;
        h = visibleH;
    }
    MFVideoArea aperture{};
    if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<BYTE*>(&aperture),
                                sizeof(aperture), nullptr)) &&
        !aperture.OffsetX.value && !aperture.OffsetY.value && aperture.Area.cx > 0 && aperture.Area.cy > 0 &&
        UINT(aperture.Area.cx) <= w && UINT(aperture.Area.cy) <= h) {
        w = aperture.Area.cx;
        h = aperture.Area.cy;
    }
    auto angle = MFGetAttributeUINT32(info, MF_MT_VIDEO_ROTATION, 0);
    unsigned turns = (angle <= 270 && angle % 90 == 0) ? angle / 90 : 0;
    UINT32 a{}, b{};
    double pixel = 1.;
    if (SUCCEEDED(MFGetAttributeRatio(info, MF_MT_PIXEL_ASPECT_RATIO, &a, &b)) && a && b)
        pixel = std::clamp(double(a) / b, .1, 10.);
    double k = std::min({(turns % 2 ? 140. : 224.) / (w * pixel), (turns % 2 ? 224. : 140.) / h, 1.});
    int tw = std::max(1L, std::lround(w * pixel * k)), th = std::max(1L, std::lround(h * k));
    auto image = std::make_unique<Gdiplus::Bitmap>(tw, th, PixelFormat32bppRGB);
    Gdiplus::BitmapData out{};
    Gdiplus::Rect r(0, 0, tw, th);
    if (image->LockBits(&r, Gdiplus::ImageLockModeWrite, PixelFormat32bppRGB, &out) != Gdiplus::Ok)
        return false;
    auto first = input.data + (pitch < 0 ? (h - 1) * line : 0);
    bool hd = MFGetAttributeUINT32(info, MF_MT_YUV_MATRIX,
                                   h >= 720 ? MFVideoTransferMatrix_BT709 : MFVideoTransferMatrix_BT601) ==
              MFVideoTransferMatrix_BT709;
    bool full = MFGetAttributeUINT32(info, MF_MT_VIDEO_NOMINAL_RANGE, 0) == MFNominalRange_0_255;
    // Bounded area sampling. On NV12, convert only the thumbnail instead
    // of making a full-size RGB copy of every intermediate video frame.
    auto byte = [](int v) { return BYTE(std::clamp((v + 128) >> 8, 0, 255)); };
    int nx = std::clamp(int(w) / tw, 1, 4), ny = std::clamp(int(h) / th, 1, 4), count = nx * ny;
    for (int y = 0; y < th && !task.cancelled; ++y) {
        auto dst = static_cast<BYTE*>(out.Scan0) + y * out.Stride;
        for (int x = 0; x < tw; ++x, dst += 4) {
            int c0 = 0, c1 = 0, c2 = 0;
            for (int j = 0; j < ny; ++j) {
                auto sy = UINT(uint64_t(2 * (y * ny + j) + 1) * h / (2 * th * ny));
                auto src = first + ptrdiff_t(sy) * pitch;
                for (int i = 0; i < nx; ++i) {
                    auto sx = UINT(uint64_t(2 * (x * nx + i) + 1) * w / (2 * tw * nx));
                    if (nv12) {
                        auto uv = chroma + (sy / 2) * line + (sx & ~1u);
                        c0 += src[sx];
                        c1 += uv[0];
                        c2 += uv[1];
                    } else {
                        c0 += src[sx * 4];
                        c1 += src[sx * 4 + 1];
                        c2 += src[sx * 4 + 2];
                    }
                }
            }
            if (nv12) {
                int luma = full ? 256 * c0 / count : 298 * (c0 - 16 * count) / count;
                int u = (c1 + count / 2) / count - 128, v = (c2 + count / 2) / count - 128;
                dst[0] = byte(luma + u * (full ? (hd ? 475 : 454) : (hd ? 541 : 516)));
                dst[1] = byte(luma - u * (full ? (hd ? 48 : 88) : (hd ? 55 : 100)) -
                              v * (full ? (hd ? 120 : 183) : (hd ? 136 : 208)));
                dst[2] = byte(luma + v * (full ? (hd ? 403 : 359) : (hd ? 459 : 409)));
            } else {
                dst[0] = BYTE((c0 + count / 2) / count);
                dst[1] = BYTE((c1 + count / 2) / count);
                dst[2] = BYTE((c2 + count / 2) / count);
            }
            dst[3] = 255;
        }
    }
    image->UnlockBits(&out);
    if (task.cancelled || (turns && image->RotateFlip(Gdiplus::RotateFlipType(turns)) != Gdiplus::Ok))
        return false;
    task.image = std::move(image);
    return true;
}
bool audio(IMFSourceReader* reader, IMFMediaType* type, Task& task, DWORD index) {
    UINT32 channels{}, hz{}, bits{};
    if (FAILED(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) || !channels || channels > 32 ||
        FAILED(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &hz)) || !hz ||
        FAILED(type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits)) || bits != 16)
        return false;
    constexpr int bins = 768;
    std::vector<BYTE> peaks(bins);
    // Decode short tracks sequentially. Sample long recordings in fixed
    // windows, avoiding unbounded scans and retaining no PCM between reads.
    int windows = task.duration > 180 ? 96 : 1;
    bool any = false;
    for (int i = 0; i < windows && !task.cancelled; i++) {
        double start = task.duration * i / windows;
        if (i && !seekReader(reader, start)) break;
        BYTE peak = 0;
        for (int n = 0; n < (windows == 1 ? 24000 : 16) && !task.cancelled; n++) {
            DWORD flags{};
            LONGLONG stamp{};
            ComPtr<IMFSample> sample;
            if (FAILED(reader->ReadSample(index, 0, nullptr, &flags, &stamp, &sample)) ||
                flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED))
                return false;
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
            if (!sample) continue;
            Locked input;
            if (!input.lock(sample.Get()) || input.size > 16 * 1024 * 1024) return false;
            auto pcm = reinterpret_cast<const SHORT*>(input.data);
            double t = std::max(0., stamp / ticks);
            for (unsigned j = 0; j + channels <= input.size / 2; j += channels) {
                int level = 0;
                for (unsigned c = 0; c < channels; c++)
                    level = std::max(level, std::abs(int(pcm[j + c])));
                BYTE magnitude = BYTE(std::min(255, level >> 7));
                if (windows == 1) {
                    int bin =
                        int(std::min(double(bins - 1), (t + double(j / channels) / hz) * bins / task.duration));
                    peaks[bin] = std::max(peaks[bin], magnitude);
                } else
                    peak = std::max(peak, magnitude);
                any = true;
            }
            if (windows > 1 && t >= start + .12) break;
        }
        if (windows > 1)
            std::fill(peaks.begin() + i * bins / windows, peaks.begin() + (i + 1) * bins / windows, peak);
    }
    if (!any || task.cancelled) return false;
    task.peaks = std::move(peaks);
    return true;
}
} // namespace
bool timelineSample(const Path& path, Task& task) try {
    if (task.cancelled || !(task.duration > 0 && task.duration < 1.e9) || !std::isfinite(task.seconds))
        return false;
    Foundation foundation;
    if (!foundation.started) return false;
    ComPtr<IMFByteStream> stream;
    ComPtr<IMFAttributes> settings;
    ComPtr<IMFSourceReader> reader;
    ComPtr<IMFMediaType> type, actual;
    bool video = task.type == Task::videoFrame;
    DWORD index = video ? videoStream : audioStream;
    if (FAILED(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, path.c_str(),
                            &stream)) ||
        FAILED(MFCreateAttributes(&settings, 1)) ||
        (video && FAILED(settings->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE))) ||
        FAILED(MFCreateSourceReaderFromByteStream(stream.Get(), settings.Get(), &reader)))
        return false;
    if (!video && task.audioIndex) {
        unsigned n = 0;
        for (index = 0; index < 128; ++index) {
            ComPtr<IMFMediaType> native;
            GUID major{};
            if (FAILED(reader->GetNativeMediaType(index, 0, &native)) || FAILED(native->GetMajorType(&major)))
                return false;
            if (major == MFMediaType_Audio && n++ == task.audioIndex) break;
        }
        if (index == 128) return false;
    }
    if (FAILED(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE)) ||
        FAILED(reader->SetStreamSelection(index, TRUE)) || FAILED(MFCreateMediaType(&type)) ||
        FAILED(type->SetGUID(MF_MT_MAJOR_TYPE, video ? MFMediaType_Video : MFMediaType_Audio)) ||
        FAILED(type->SetGUID(MF_MT_SUBTYPE, video ? MFVideoFormat_NV12 : MFAudioFormat_PCM)) ||
        (!video && FAILED(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16))) ||
        (FAILED(reader->SetCurrentMediaType(index, nullptr, type.Get())) &&
         (!video || FAILED(type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)) ||
          FAILED(reader->SetCurrentMediaType(index, nullptr, type.Get())))) ||
        FAILED(reader->GetCurrentMediaType(index, &actual)))
        return false;
    return video ? movie(reader.Get(), task) : audio(reader.Get(), actual.Get(), task, index);
} catch (...) {
    return false;
}
} // namespace lp
