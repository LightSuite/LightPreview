#include "view.h"
#include <commdlg.h>
namespace lp {
namespace {
float ratio(const ViewWindow& v) {
    return float(v.canvas().w) / std::max(1L, v.imageRect.right - v.imageRect.left);
}
Gdiplus::RectF boxFor(const ViewWindow& v, const Stroke& s) {
    auto b = boundsOf(s);
    float k = ratio(v);
    Gdiplus::RectF r(v.imageRect.left + b.X / k, v.imageRect.top + b.Y / k, b.Width / k, b.Height / k);
    float extra = std::max(float(v.px(4)), s.width / (2 * k));
    r.Inflate(extra, extra);
    return r;
}
} // namespace
void ViewWindow::rememberChange(MarkChange::Action action, int index) {
    // Keep a bounded per-page history. Adding a stroke doesn't copy any vertices.
    size_t total = action == MarkChange::add ? 0 : strokes[index].points.size();
    for (auto& c : changes)
        total += c.before.points.size();
    while (!changes.empty() && (changes.size() >= 48 || total > 100000)) {
        total -= changes.front().before.points.size();
        changes.erase(changes.begin());
    }
    changes.push_back({action, index, action == MarkChange::add ? Stroke{} : strokes[index]});
}
void ViewWindow::drawSelection(Gdiplus::Graphics& g) {
    if (!editingMarks || !selected()) return;
    using namespace Gdiplus;
    auto r = boxFor(*this, strokes[selectedMark]);
    Pen edge(Color(255, 32, 121, 228), float(px(2)));
    edge.SetDashStyle(DashStyleDash);
    g.DrawRectangle(&edge, r);
    SolidBrush fill(Color(255, 32, 121, 228));
    float a = float(px(6));
    g.FillRectangle(&fill, r.GetRight() - a, r.GetBottom() - a, 2 * a, 2 * a);
}
void ViewWindow::markClick(POINT p) {
    float x = float(p.x), y = float(p.y);
    resizingMark = false;
    if (selected()) {
        auto b = boxFor(*this, strokes[selectedMark]);
        resizingMark = std::abs(b.GetRight() - x) <= px(9) && std::abs(b.GetBottom() - y) <= px(9);
    }
    if (!resizingMark) {
        selectedMark = -1;
        for (int i = int(strokes.size()) - 1; i >= 0; --i)
            if (boxFor(*this, strokes[i]).Contains(x, y)) {
                selectedMark = i;
                break;
            }
    }
    if (selected()) {
        last = p;
        drag = true;
        SetCapture(window);
    }
    InvalidateRect(window, &body, FALSE);
}
void ViewWindow::markMove(POINT p) {
    if (!selected() || !drag || !picture() || (p.x == last.x && p.y == last.y && !movingMark)) return;
    auto& s = strokes[selectedMark];
    if (!movingMark) {
        beforeMove = s;
        movingMark = true;
    }
    auto b = boundsOf(beforeMove);
    float k = ratio(*this), dx = (p.x - last.x) * k, dy = (p.y - last.y) * k;
    auto size = canvas();
    float w = float(size.w), h = float(size.h);
    float sx = 1, sy = 1;
    if (resizingMark) {
        if (b.Width > 0) sx = std::clamp(1 + dx / b.Width, .05f, 32.f);
        if (b.Height > 0) sy = std::clamp(1 + dy / b.Height, .05f, 32.f);
        if (s.caption || s.tool == Tool::signature) sx = sy = (b.Width >= b.Height ? sx : sy);
        sx = std::min(sx, std::max(.01f, (w - b.X) / std::max(.01f, b.Width)));
        sy = std::min(sy, std::max(.01f, (h - b.Y) / std::max(.01f, b.Height)));
        if (s.caption || s.tool == Tool::signature) sx = sy = std::min(sx, sy);
        dx = dy = 0;
    } else {
        dx = std::clamp(dx, -b.X, std::max(-b.X, w - b.GetRight()));
        dy = std::clamp(dy, -b.Y, std::max(-b.Y, h - b.GetBottom()));
    }
    for (size_t i = 0; i < s.points.size(); ++i) {
        auto q = beforeMove.points[i];
        s.points[i] = {b.X + dx + (q.X - b.X) * sx, b.Y + dy + (q.Y - b.Y) * sy};
    }
    if (resizingMark && s.caption) {
        if (s.caption == beforeMove.caption) s.caption = std::make_shared<CaptionStyle>(*s.caption);
        s.caption->size = beforeMove.caption->size * sx;
    }
    InvalidateRect(window, &body, FALSE);
}
void ViewWindow::markRelease() {
    if (movingMark && selected()) {
        std::swap(beforeMove, strokes[selectedMark]);
        rememberChange(MarkChange::modify, selectedMark);
        strokes[selectedMark] = std::move(beforeMove);
    }
    beforeMove = {};
    movingMark = resizingMark = false;
}
void ViewWindow::editMark(Command cmd) {
    if (!picture() || animated() || grid) return;
    stopSlide();
    auto prompt = [&](const wchar_t* question) {
        return MessageBoxW(window, question, L"Light Preview", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) ==
               IDYES;
    };
    if (cmd == SelectMark) {
        editingMarks = !editingMarks;
        drawing = false;
        selectedMark = -1;
        note = editingMarks ? tr(L"Move · Resize at corner · C style · Del remove",
                                 L"Mover · Esquina ajusta · C estilo · Supr elimina")
                            : L"";
    } else if (cmd == SaveSign) {
        if (strokes.empty() ||
            strokes[selected() ? size_t(selectedMark) : strokes.size() - 1].tool != Tool::signature) {
            note = tr(L"Draw a signature with J first", L"Primero dibuja tu firma con J");
        } else if (!hasSignature() ||
                   prompt(tr(L"Replace your saved signature?", L"¿Reemplazar tu firma guardada?"))) {
            note = rememberSignature(strokes, selectedMark)
                       ? tr(L"Signature saved for this Windows user",
                            L"Firma guardada para este usuario de Windows")
                       : tr(L"Could not save this signature", L"No se pudo guardar la firma");
        }
    } else if (cmd == ForgetSign) {
        if (prompt(tr(L"Delete your saved signature?", L"¿Eliminar tu firma guardada?")))
            note = forgetSignature() ? tr(L"Saved signature removed", L"Firma guardada eliminada")
                                     : tr(L"Could not remove the signature", L"No se pudo eliminar la firma");
    } else if (cmd == InsertSign) {
        Stroke sign{};
        if (strokes.size() >= 1024 || !recallSignature(sign)) return;
        auto b = boundsOf(sign);
        RECT visible{};
        if (!IntersectRect(&visible, &body, &imageRect)) return;
        float k = ratio(*this);
        float scale = k * std::min(std::min(float(px(180)), .75f * (visible.right - visible.left)) /
                                       std::max(1.f, b.Width),
                                   .5f * (visible.bottom - visible.top) / std::max(1.f, b.Height));
        float x = k * ((visible.left + visible.right) * .5f - imageRect.left) - b.Width * scale * .5f;
        float y = k * ((visible.top + visible.bottom) * .5f - imageRect.top) - b.Height * scale * .5f;
        for (auto& p : sign.points) {
            p.X = x + scale * (p.X - b.X);
            p.Y = y + scale * (p.Y - b.Y);
        }
        sign.width = std::max(.5f, k * px(2));
        selectedMark = int(strokes.size());
        rememberChange(MarkChange::add, selectedMark);
        strokes.push_back(std::move(sign));
        drawing = false;
        editingMarks = true;
        note = tr(L"Drag signature into place", L"Arrastra la firma a su posición");
    } else if (selected()) {
        auto& s = strokes[selectedMark];
        if (cmd == EditLabel && s.caption) {
            auto b = boxFor(*this, s);
            captionMark = selectedMark;
            startText({std::max(body.left, LONG(b.X)), std::max(body.top, LONG(b.Y))});
            if (!caption) captionMark = -1;
            return;
        } else if (cmd == DuplicateMark && strokes.size() < 1024) {
            Stroke copy = s;
            float d = ratio(*this) * px(14);
            for (auto& p : copy.points) {
                p.X += d;
                p.Y += d;
            }
            selectedMark = int(strokes.size());
            rememberChange(MarkChange::add, selectedMark);
            strokes.push_back(std::move(copy));
        } else if (cmd == DeleteMark) {
            rememberChange(MarkChange::remove, selectedMark);
            strokes.erase(strokes.begin() + selectedMark);
            selectedMark = -1;
        } else if (cmd == Style) {
            COLORREF color = RGB(s.color >> 16, s.color >> 8, s.color);
            Stroke revised = s;
            if (s.caption) {
                LOGFONTW font{};
                auto style = *s.caption;
                float k = ratio(*this);
                font.lfHeight = -std::max(1L, LONG(style.size / k));
                font.lfWeight = (style.style & Gdiplus::FontStyleBold) ? FW_BOLD : FW_NORMAL;
                font.lfItalic = (style.style & Gdiplus::FontStyleItalic) != 0;
                font.lfUnderline = (style.style & Gdiplus::FontStyleUnderline) != 0;
                font.lfStrikeOut = (style.style & Gdiplus::FontStyleStrikeout) != 0;
                wcscpy_s(font.lfFaceName, style.face.c_str());
                CHOOSEFONTW dialog{sizeof(dialog)};
                dialog.hwndOwner = window;
                dialog.lpLogFont = &font;
                dialog.rgbColors = color;
                dialog.Flags =
                    CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_EFFECTS | CF_TTONLY | CF_NOVERTFONTS;
                if (!ChooseFontW(&dialog)) return;
                color = dialog.rgbColors;
                style.face = font.lfFaceName;
                style.size = std::max(1L, std::abs(font.lfHeight)) * k;
                style.style = (font.lfWeight >= FW_BOLD ? 1 : 0) | (font.lfItalic ? 2 : 0) |
                              (font.lfUnderline ? 4 : 0) | (font.lfStrikeOut ? 8 : 0);
                if (!makeCaption(revised, std::move(style), {})) return;
            } else {
                static COLORREF colors[16]{};
                CHOOSECOLORW dialog{sizeof(dialog)};
                dialog.hwndOwner = window;
                dialog.rgbResult = color;
                dialog.lpCustColors = colors;
                dialog.Flags = CC_RGBINIT | CC_FULLOPEN;
                if (!ChooseColorW(&dialog)) return;
                color = dialog.rgbResult;
            }
            revised.color = (s.color & 0xff000000u) | RGB(GetBValue(color), GetGValue(color), GetRValue(color));
            rememberChange(MarkChange::modify, selectedMark);
            s = std::move(revised);
        } else if ((cmd == Thicker || cmd == Thinner) && !s.caption) {
            rememberChange(MarkChange::modify, selectedMark);
            s.width = std::clamp(s.width * (cmd == Thicker ? 1.25f : .8f), .25f, 256.f);
        }
    }
    controls();
}
} // namespace lp
