#pragma once
#include "windows.h"
#include <atomic>

namespace lp {
// Positions are fractions of the unscaled page or image.
struct Box {
    float l{}, t{}, r{}, b{};
};
struct Word {
    Box box;
    Path value;
    wchar_t before{};
};
struct Link {
    Box box;
    Path url;
    int page = -1;
};
struct Reading {
    std::vector<Word> words;
    std::vector<Link> links;
    bool ocr{};
    Path selected(int first, int last) const;
    int find(View query, int from, bool backward, int& first, int& last) const;
};
struct PageEdit;
struct Task {
    enum Type { pdfText, ocrText, detail, miniature, neighbor, searchPage, videoFrame, wave } type;
    Reading layer;
    double seconds{}, duration{};
    unsigned audioIndex{};
    std::atomic_bool cancelled{};
    std::vector<BYTE> peaks;
    Bitmap image;
    std::shared_ptr<const PageEdit> edits;
    ComPtr<IUnknown> gray;
    Box source{};
    RECT target{}, viewport{};
    unsigned w{}, h{}, turns{}, page{};
};
inline constexpr unsigned maxDetailPixels = 4 * 1024 * 1024;
inline constexpr unsigned maxPdfPixels = maxDetailPixels;
bool timelineSample(const Path& path, Task& task);
bool webAddress(View address);
Bitmap renderPdfRegion(const Path& path, unsigned page, Box area, unsigned width, unsigned height);
bool readPdfText(const Path& path, unsigned page, Reading& out);
bool captureText(Gdiplus::Bitmap& bitmap, Task& frame);
bool recognizeText(Task& frame);
bool copyText(HWND owner, const Path& text);
} // namespace lp
