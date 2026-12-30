#include "markup.h"

namespace lp {
void drawStrokes(Gdiplus::Graphics& g, const std::vector<Stroke>& strokes) {
    using namespace Gdiplus;
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    for (auto& stroke : strokes) {
        Pen p(Color(stroke.color), stroke.width);
        p.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
        p.SetLineJoin(LineJoinRound);
        if (stroke.points.size() < 2) continue;
        auto a = stroke.points.front(), b = stroke.points.back();
        if (stroke.tool == Tool::pen)
            g.DrawLines(&p, stroke.points.data(), INT(stroke.points.size()));
        else if (stroke.tool == Tool::text && stroke.points.size() == stroke.types.size()) {
            GraphicsPath glyphs(stroke.points.data(), stroke.types.data(), INT(stroke.points.size()),
                                FillModeWinding);
            SolidBrush fill(Color{stroke.color});
            g.FillPath(&fill, &glyphs);
        } else if (stroke.tool == Tool::signature) {
            size_t first = 0;
            for (size_t i = 1; i <= stroke.points.size(); ++i) {
                if (i != stroke.points.size() && (i >= stroke.types.size() || !stroke.types[i])) continue;
                if (i - first > 2)
                    g.DrawCurve(&p, stroke.points.data() + first, INT(i - first), .4f);
                else if (i - first == 2)
                    g.DrawLine(&p, stroke.points[first], stroke.points[first + 1]);
                first = i;
            }
        } else if (stroke.tool == Tool::arrow) {
            p.SetEndCap(LineCapArrowAnchor);
            g.DrawLine(&p, a, b);
        } else {
            auto box = RectF(std::min(a.X, b.X), std::min(a.Y, b.Y), std::abs(b.X - a.X), std::abs(b.Y - a.Y));
            if (stroke.tool == Tool::crop) {
                Pen edge(Color(255, 25, 32, 45), stroke.width * .8f);
                g.DrawRectangle(&edge, box);
                p.SetDashStyle(DashStyleDash);
                p.SetWidth(stroke.width * .6f);
                p.SetColor(Color(255, 255, 255, 255));
            }
            if (stroke.tool == Tool::ellipse)
                g.DrawEllipse(&p, box);
            else
                g.DrawRectangle(&p, box);
        }
    }
}
// Store ink and crop coordinates independently of the display resolution.
Bitmap cropCanvas(Gdiplus::Bitmap& image, const Transform& crop, Extent canvas) {
    if (crop.x < 0 || crop.y < 0 || crop.w < 1 || crop.h < 1 || unsigned(crop.x) + crop.w > canvas.w ||
        unsigned(crop.y) + crop.h > canvas.h)
        return {};
    int w = int(image.GetWidth()), h = int(image.GetHeight());
    if (w <= 0 || h <= 0) return {};
    int x = std::min(w - 1, MulDiv(crop.x, w, canvas.w)), y = std::min(h - 1, MulDiv(crop.y, h, canvas.h));
    int right = std::max(x + 1, MulDiv(crop.x + crop.w, w, canvas.w));
    int bottom = std::max(y + 1, MulDiv(crop.y + crop.h, h, canvas.h));
    Bitmap result(image.Clone(x, y, right - x, bottom - y, PixelFormat32bppPARGB));
    if (!result || result->GetLastStatus() != Gdiplus::Ok) return {};
    return result;
}
bool transformPage(Bitmap& page, const std::vector<Transform>& transforms, float& width, float& height,
                   Extent* canvas) {
    Extent size = canvas ? *canvas : Extent{page->GetWidth(), page->GetHeight()};
    for (auto& t : transforms) {
        if (t.turns) {
            if (page->RotateFlip(t.turns > 0 ? Gdiplus::Rotate90FlipNone : Gdiplus::Rotate270FlipNone) !=
                Gdiplus::Ok)
                return false;
            std::swap(width, height);
            std::swap(size.w, size.h);
        } else {
            auto crop = cropCanvas(*page, t, size);
            if (!crop) return false;
            width *= float(t.w) / size.w;
            height *= float(t.h) / size.h;
            size = {unsigned(t.w), unsigned(t.h)};
            page = std::move(crop);
        }
    }
    if (canvas) *canvas = size;
    return true;
}
} // namespace lp
