#include "view.h"
namespace lp {
void ViewWindow::pageReset(bool reset) {
    miniJob.reset();
    neighborJob.reset();
    following.reset();
    if (reset) {
        strip = false;
        stripStart = 0;
        flowJump = false;
        for (auto& m : mini)
            m = {};
    }
}
void ViewWindow::positionPage(int offset) {
    if (!picture() || kind() != Kind::pdf) return;
    panX = 0;
    int h = int(std::lround(content->bitmap->GetHeight() * fitScale() * zoom));
    panY = (h - height()) / 2 - offset;
    imageBounds();
}
void ViewWindow::alignPage() {
    positionPage(0);
}
void ViewWindow::scrollPage(int delta) {
    if (!delta || !picture() || kind() != Kind::pdf || drag) return;
    imageBounds();
    int distance = std::max(1, MulDiv(std::abs(delta), std::max(px(48), height() / 8), WHEEL_DELTA));
    int pos = body.top - imageRect.top + (delta > 0 ? -distance : distance);
    int end = imageRect.bottom - imageRect.top + px(10);
    if ((pos < 0 && page) || (pos >= end && page + 1 < pageCount)) {
        flowPosition = pos < 0 ? pos : pos - end;
        flowJump = true;
        filePage(pos < 0 ? -1 : 1);
        return;
    }
    positionPage(pos);
    InvalidateRect(window, &body, FALSE);
}
void ViewWindow::stripScroll(int step) {
    if (!strip || !pageCount) return;
    int rows = std::clamp(height() / px(150), 1, 12);
    if (!step && (int(page) < stripStart || int(page) >= stripStart + rows)) stripStart = int(page) - rows / 2;
    stripStart = std::clamp(stripStart + step, 0, std::max(0, int(pageCount) - rows));
    queueMini();
    RECT r{pageWidth(), body.top, body.right, body.bottom};
    InvalidateRect(window, &r, FALSE);
}
void ViewWindow::queueMini() {
    if (miniJob || !strip || kind() != Kind::pdf) return;
    for (int i = 0; i < 12 && i * px(150) < height(); i++) {
        int n = stripStart + i;
        if (n >= int(pageCount)) break;
        if (unsigned(n) == page || mini[n % 12].page == n) continue;
        miniJob = std::make_shared<Task>();
        miniJob->type = Task::miniature;
        miniJob->page = unsigned(n);
        if (auto it = editedPages.find(unsigned(n)); it != editedPages.end())
            miniJob->edits = std::make_shared<PageEdit>(it->second);
        Request job{window, serial, path(), unsigned(n)};
        job.task = miniJob;
        loader.submit(std::move(job));
        break;
    }
}
void ViewWindow::pageExtras(HDC dc) {
    using namespace Gdiplus;
    int right = pageWidth(), top = imageRect.bottom + px(10);
    if (preferred.fitWidth && page + 1 < pageCount && top < body.bottom + px(96)) {
        if (!neighborJob) {
            neighborJob = std::make_shared<Task>();
            neighborJob->type = Task::neighbor;
            if (auto it = editedPages.find(page + 1); it != editedPages.end())
                neighborJob->edits = std::make_shared<PageEdit>(it->second);
            Request job{window, serial, path(), page + 1};
            job.task = neighborJob;
            loader.submit(std::move(job));
        }
        if (following && top < body.bottom) {
            Graphics g(dc);
            g.SetClip(Rect(0, body.top, right, height()));
            int h = MulDiv(int(following->GetHeight()), right, int(following->GetWidth()));
            g.DrawImage(following.get(), 0, top, right, h);
        }
    } else if (neighborJob) {
        neighborJob.reset();
        following.reset();
    }
    if (!strip) return;
    queueMini();
    auto state = SaveDC(dc);
    IntersectClipRect(dc, right, body.top, width(), body.bottom);
    auto fill = [&](RECT r, COLORREF color) {
        SetDCBrushColor(dc, color);
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    };
    fill({right, body.top, body.right, body.bottom}, background);
    fill({right, body.top, right + 1, body.bottom}, line);
    SelectObject(dc, normal);
    SetBkMode(dc, TRANSPARENT);
    for (int i = 0; i < 12 && i * px(150) < height(); i++) {
        int n = stripStart + i, y = body.top + i * px(150);
        if (n >= int(pageCount)) break;
        bool current = n == int(page);
        if (current) {
            fill({right + px(4), y + px(3), width() - px(4), y + px(147)}, hot);
            fill({right + 1, y + px(3), right + px(4), y + px(147)}, accent);
        }
        auto& m = mini[n % 12];
        auto image = current ? content->bitmap.get() : m.page == n ? m.image.get() : nullptr;
        if (image) {
            auto w = image->GetWidth(), h = image->GetHeight();
            double k = std::min(double(px(94)) / w, double(px(112)) / h);
            int dw = std::max(1, int(w * k)), dh = std::max(1, int(h * k));
            Graphics g(dc);
            g.TranslateTransform(float(right + (width() - right - dw) / 2), float(y + px(65) - dh / 2));
            g.ScaleTransform(float(dw) / w, float(dh) / h);
            g.DrawImage(image, 0, 0, int(w), int(h));
            if (current && !strokes.empty()) {
                auto inkSize = canvas();
                g.ScaleTransform(float(w) / inkSize.w, float(h) / inkSize.h);
                drawStrokes(g, strokes);
            }
        }
        RECT label{right, y + px(120), width(), y + px(145)};
        SetTextColor(dc, current ? accent : text);
        DrawTextW(dc, format(L"%d", n + 1).c_str(), -1, &label, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }
    RestoreDC(dc, state);
}
} // namespace lp
