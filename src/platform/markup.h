#pragma once
#include "reading.h"
#include <atomic>
#include <map>

namespace lp {
enum class Tool { pen, rectangle, arrow, crop, ellipse, text, signature };
struct CaptionStyle {
    Path value;
    Path face = L"Segoe UI";
    float size{};
    int style{}, turns{};
};
struct Stroke {
    std::vector<Gdiplus::PointF> points;
    Gdiplus::ARGB color;
    float width;
    Tool tool;
    std::vector<BYTE> types{}; // GDI+ outline for text, transforms with the image.
    std::shared_ptr<CaptionStyle> caption{};
};
Gdiplus::RectF boundsOf(const Stroke& stroke);
bool makeCaption(Stroke& stroke, CaptionStyle style, Gdiplus::PointF origin);
bool rememberSignature(const std::vector<Stroke>& strokes, int selected);
bool recallSignature(Stroke& stroke);
bool forgetSignature();
bool hasSignature();

struct Transform {
    int turns{}; // 0 means crop, -1 left, +1 right
    int x{}, y{}, w{}, h{};
};
struct PageEdit {
    std::vector<Transform> transforms;
    std::vector<Stroke> strokes;
    int w{}, h{};
};
using PageEdits = std::map<unsigned, PageEdit>;
constexpr UINT pdfProgress = WM_APP + 14;
void drawStrokes(Gdiplus::Graphics& g, const std::vector<Stroke>& strokes);
Bitmap cropCanvas(Gdiplus::Bitmap& image, const Transform& crop, Extent canvas);
bool transformPage(Bitmap& page, const std::vector<Transform>& transforms, float& width, float& height,
                   Extent* canvas = nullptr);
bool revisePdf(const Path&, const Path&, const PageEdits&, unsigned, std::atomic_bool&);
bool writePdf(const Path& from, const Path& out, const PageEdits& edits, unsigned expected,
              std::atomic_bool& cancel, HWND window);
class PdfSource {
    ComPtr<IUnknown> document, pdfDevice, pdfRenderer;
    Bitmap surface(IUnknown* page, UINT width, UINT height, Box rect = {});
    unsigned pages{};

  public:
    unsigned open(const Path& path);
    Bitmap tile(unsigned page, Box area, UINT width, UINT height);
    Bitmap render(unsigned page, unsigned side, Content& result, float& pointsWide, float& pointsHigh);
};
} // namespace lp
