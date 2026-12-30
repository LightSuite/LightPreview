#include "reading.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Media.Ocr.h>

namespace lp {
// Snapshot only luminance, so recognition never races GDI+ painting or
// keeps a full-color copy of the page alive on the background thread.
bool captureText(Gdiplus::Bitmap& image, Task& frame) try {
    unsigned w = image.GetWidth(), h = image.GetHeight();
    if (!w || !h || uint64_t(w) * h > 8 * 1024 * 1024) return false;
    winrt::Windows::Storage::Streams::Buffer pixels(w * h);
    pixels.Length(w * h);
    auto gray = pixels.data();
    bool rgb = image.GetPixelFormat() == PixelFormat24bppRGB;
    Gdiplus::Rect area(0, 0, w, h);
    Gdiplus::BitmapData data{};
    if (image.LockBits(&area, Gdiplus::ImageLockModeRead, rgb ? PixelFormat24bppRGB : PixelFormat32bppPARGB,
                       &data) != Gdiplus::Ok)
        return false;
    for (unsigned y = 0; y < h; ++y) {
        auto row = static_cast<BYTE*>(data.Scan0) + ptrdiff_t(y) * data.Stride;
        for (unsigned x = 0; x < w; ++x, row += rgb ? 3 : 4)
            *gray++ = BYTE(((77 * row[2] + 150 * row[1] + 29 * row[0]) >> 8) + (rgb ? 0 : 255 - row[3]));
    }
    image.UnlockBits(&data);
    frame.w = w;
    frame.h = h;
    frame.gray = static_cast<IUnknown*>(winrt::get_abi(pixels.as<winrt::Windows::Storage::Streams::IBuffer>()));
    return true;
} catch (...) {
    return false;
}

bool recognizeText(Task& task) try {
    using namespace winrt::Windows::Media::Ocr;
    using namespace winrt::Windows::Graphics::Imaging;
    auto& result = task.layer;
    result.ocr = true;
    unsigned w = task.w, h = task.h;
    winrt::Windows::Storage::Streams::IBuffer gray{nullptr};
    winrt::attach_abi(gray, task.gray.Detach());
    if (!gray || std::max(w, h) > OcrEngine::MaxImageDimension()) return false;
    auto engine = OcrEngine::TryCreateFromUserProfileLanguages();
    if (!engine) {
        auto languages = OcrEngine::AvailableRecognizerLanguages();
        if (!languages.Size()) return false;
        engine = OcrEngine::TryCreateFromLanguage(languages.GetAt(0));
    }
    if (!engine) return false;
    auto bitmap =
        SoftwareBitmap::CreateCopyFromBuffer(gray, BitmapPixelFormat::Gray8, w, h, BitmapAlphaMode::Ignore);
    gray = nullptr;
    auto recognized = engine.RecognizeAsync(bitmap).get();
    for (auto const& line : recognized.Lines()) {
        wchar_t before = result.words.empty() ? L'\0' : L'\n';
        for (auto const& word : line.Words()) {
            auto rect = word.BoundingRect();
            result.words.push_back(
                {{rect.X / w, rect.Y / h, (rect.X + rect.Width) / w, (rect.Y + rect.Height) / h},
                 Path(word.Text()),
                 before});
            before = L' ';
        }
    }
    return !result.words.empty();
} catch (...) {
    return false;
}

bool copyText(HWND owner, const Path& value) {
    if (value.empty()) return false;
    auto size = (value.size() + 1) * sizeof(wchar_t);
    auto block = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!block) return false;
    auto target = GlobalLock(block);
    if (target) {
        memcpy(target, value.c_str(), size);
        GlobalUnlock(block);
        if (OpenClipboard(owner)) {
            bool ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, block);
            CloseClipboard();
            if (ok) return true;
        }
    }
    GlobalFree(block);
    return false;
}
} // namespace lp
