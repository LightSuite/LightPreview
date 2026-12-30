#include "markup.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.FileProperties.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Media.Editing.h>
#include <winrt/Windows.Media.MediaProperties.h>
#include <winrt/Windows.Media.Transcoding.h>
#include <winrt/Windows.UI.h>
#include <shcore.h>

namespace lp {
using namespace winrt::Windows;
using namespace Storage;
using namespace Foundation;
using namespace ApplicationModel::DataTransfer;

Bitmap mediaCover(const Path& path, bool thumbnail) {
    using namespace Storage::FileProperties;
    auto file = StorageFile::GetFileFromPathAsync(path).get();
    auto image = file.GetThumbnailAsync(ThumbnailMode::SingleItem, thumbnail ? 224 : 512,
                                        ThumbnailOptions::ResizeThumbnail)
                     .get();
    if (!image || image.Type() != ThumbnailType::Image) return {};
    ComPtr<IStream> stream;
    winrt::check_hresult(CreateStreamOverRandomAccessStream(winrt::get_unknown(image), IID_PPV_ARGS(&stream)));
    Content scratch;
    return decodeStream(stream.Get(), scratch, 0, thumbnail ? 224 : 512);
}

Bitmap renderPdf(const Path& path, unsigned page, unsigned side, Content& result) {
    PdfSource source;
    result.pages = source.open(path);
    if (page >= result.pages) return {};
    float w{}, h{};
    return source.render(page, side, result, w, h);
}

unsigned PdfSource::open(const Path& path) {
    ComPtr<IStream> input;
    winrt::check_hresult(
        SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &input));
    Streams::IRandomAccessStream source{nullptr};
    winrt::check_hresult(CreateRandomAccessStreamOverStream(
        input.Get(), BSOS_DEFAULT, winrt::guid_of<Streams::IRandomAccessStream>(), winrt::put_abi(source)));
    auto pdf = Data::Pdf::PdfDocument::LoadFromStreamAsync(source).get();
    document = winrt::get_unknown(pdf);
    return pages = pdf.PageCount();
}

Bitmap PdfSource::tile(unsigned page, Box area, UINT width, UINT height) try {
    if (!document || page >= pages || !width || !height || uint64_t(width) * height > maxPdfPixels ||
        !(area.l >= 0 && area.r <= 1 && area.t >= 0 && area.b <= 1 && area.r > area.l && area.b > area.t))
        return {};
    Data::Pdf::PdfDocument pdf{nullptr};
    winrt::copy_from_abi(pdf, document.Get());
    auto sheet = pdf.GetPage(page);
    auto s = sheet.Size();
    auto bitmap = surface(winrt::get_unknown(sheet), width, height,
                          {s.Width * area.l, s.Height * area.t, s.Width * area.r, s.Height * area.b});
    sheet.Close();
    return bitmap;
} catch (...) {
    return {};
}

// This is the persistent coordinate system for edits and flattened copies.
// A preview may have fewer or more pixels than this canvas.
Extent pdfCanvas(float width, float height, unsigned side, double& scale) {
    static const float density = GetDpiForSystem() > 120 || GetSystemMetrics(SM_CYSCREEN) > 1600 ? 2.f : 1.5f;
    float s = std::min(density, float(std::min(2800u, side)) / std::max(width, height));
    scale = s;
    return {std::max(1u, unsigned(width * s)), std::max(1u, unsigned(height * s))};
}

Bitmap PdfSource::render(unsigned page, unsigned side, Content& result, float& pointsWide, float& pointsHigh) {
    using namespace Data::Pdf;
    PdfDocument pdf{nullptr};
    winrt::copy_from_abi(pdf, document.Get());
    auto sheet = pdf.GetPage(page);
    auto size = sheet.Size();
    if (!(size.Width > 0 && size.Height > 0 && size.Width < 1e6f && size.Height < 1e6f)) return {};
    pointsWide = size.Width * .75f;
    pointsHigh = size.Height * .75f;
    auto [width, height] = pdfCanvas(size.Width, size.Height, side, result.pdfScale);
    if (auto bitmap = surface(winrt::get_unknown(sheet), width, height)) {
        sheet.Close();
        result.width = width;
        result.height = height;
        return bitmap;
    }
    PdfPageRenderOptions settings;
    settings.BitmapEncoderId(Graphics::Imaging::BitmapEncoder::BmpEncoderId());
    settings.DestinationWidth(width);
    settings.DestinationHeight(height);
    Streams::InMemoryRandomAccessStream buffer;
    sheet.RenderToStreamAsync(buffer, settings).get();
    sheet.Close();
    buffer.Seek(0);
    ComPtr<IStream> stream;
    winrt::check_hresult(CreateStreamOverRandomAccessStream(winrt::get_unknown(buffer), IID_PPV_ARGS(&stream)));
    return decodeStream(stream.Get(), result, 0, side);
}

static winrt::fire_and_forget sendFile(DataRequest request, Path path) {
    DataRequestDeferral deferral{nullptr};
    try {
        deferral = request.GetDeferral();
        auto item = co_await StorageFile::GetFileFromPathAsync(path);
        auto data = request.Data();
        data.Properties().Title(item.Name());
        auto items = winrt::single_threaded_vector<IStorageItem>();
        items.Append(item);
        data.SetStorageItems(items, true);
    } catch (...) {
        try {
            request.FailWithDisplayText(tr(L"File unavailable.", L"Archivo no disponible."));
        } catch (...) {
        }
    }
    try {
        if (deferral) deferral.Complete();
    } catch (...) {
    }
}

void share(HWND owner, const Path& path) {
    try {
        static DataTransferManager current{nullptr};
        static winrt::event_token subscription{};
        auto interop = winrt::get_activation_factory<DataTransferManager, IDataTransferManagerInterop>();
        if (current) current.DataRequested(subscription);
        current = nullptr;
        winrt::check_hresult(
            interop->GetForWindow(owner, winrt::guid_of<DataTransferManager>(), winrt::put_abi(current)));
        subscription = current.DataRequested(
            [path](const auto&, const DataRequestedEventArgs& event) { sendFile(event.Request(), path); });
        winrt::check_hresult(interop->ShowShareUIForWindow(owner));
    } catch (...) {
        MessageBoxW(owner, tr(L"Windows sharing is unavailable.", L"Compartir no está disponible en Windows."),
                    L"Light Preview", MB_ICONINFORMATION);
    }
}

template <class Track> static void setRange(Track& track, Range range) {
    auto length = track.OriginalDuration().count();
    int64_t start = int64_t(range.start * 10000000.);
    int64_t end = std::min(length, int64_t(range.end * 10000000.));
    if (start < 0 || end <= start) throw winrt::hresult_invalid_argument();
    track.TrimTimeFromStart(TimeSpan(start));
    track.TrimTimeFromEnd(TimeSpan(length - end));
}

void trim(HWND window, const Path& path, const Path& out, Range range, bool video, unsigned audioIndex,
          bool multipleAudio) {
    using namespace Media::Editing;
    using namespace Media::MediaProperties;
    using namespace Media::Transcoding;
    if (copyRange(path, out, range, video, audioIndex)) {
        PostMessageW(window, exportMessage, TRUE, 2);
        return;
    }
    if (extension(out) == L"wav" || (!video && (multipleAudio || audioIndex))) {
        PostMessageW(window, exportMessage, FALSE, 3);
        return;
    }
    if (window &&
        MessageBoxW(
            window,
            tr(L"This cut requires re-encoding and may reduce quality. Save a new copy anyway?",
               L"Este corte requiere recodificar y puede perder calidad. ¿Guardar una copia de todos modos?"),
            L"Light Preview", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
        PostMessageW(window, exportMessage, FALSE, 4);
        return;
    }
    bool done = false;
    StorageFile output{nullptr};
    try {
        auto file = StorageFile::GetFileFromPathAsync(path).get();
        MediaComposition composition;
        MediaEncodingProfile settings{nullptr};
        if (video) {
            auto clip = MediaClip::CreateFromFileAsync(file).get();
            if (audioIndex || clip.EmbeddedAudioTracks().Size() > 1)
                clip.SelectedEmbeddedAudioTrackIndex(audioIndex);
            setRange(clip, range);
            composition.Clips().Append(clip);
            settings = MediaEncodingProfile::CreateMp4(VideoEncodingQuality::HD1080p);
            auto source = clip.GetVideoEncodingProperties();
            auto videoOut = settings.Video();
            const auto width = source.Width(), height = source.Height();
            if (width >= 2 && height >= 2 && width <= 8192 && height <= 8192) {
                videoOut.Width(width & ~1u);
                videoOut.Height(height & ~1u);
                auto rate = source.FrameRate();
                if (rate.Denominator() && double(rate.Numerator()) / rate.Denominator() >= 1. &&
                    double(rate.Numerator()) / rate.Denominator() <= 120.) {
                    videoOut.FrameRate().Numerator(rate.Numerator());
                    videoOut.FrameRate().Denominator(rate.Denominator());
                }
                videoOut.Bitrate(
                    std::clamp(std::max(source.Bitrate(), width * height * 5u), 500000u, 64000000u));
            }
        } else {
            auto track = BackgroundAudioTrack::CreateFromFileAsync(file).get();
            setRange(track, range);
            // A composition's timeline follows its clips, even for an
            // audio-only output. The color clip sets its exact duration.
            composition.Clips().Append(
                MediaClip::CreateFromColor(UI::Colors::Black(), track.TrimmedDuration()));
            composition.BackgroundAudioTracks().Append(track);
            settings = MediaEncodingProfile::CreateM4a(AudioEncodingQuality::High);
        }
        auto dir = StorageFolder::GetFolderFromPathAsync(out.substr(0, out.find_last_of('\\') + 1)).get();
        output = dir.CreateFileAsync(Path(basename(out)), CreationCollisionOption::FailIfExists).get();
        done = composition.RenderToFileAsync(output, MediaTrimmingPreference::Precise, settings).get() ==
               TranscodeFailureReason::None;
    } catch (...) {
    }
    if (!done && output) {
        try {
            output.DeleteAsync(StorageDeleteOption::PermanentDelete).get();
        } catch (...) {
        }
    }
    PostMessageW(window, exportMessage, done, 0);
}
} // namespace lp
