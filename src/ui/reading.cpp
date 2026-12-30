#include "view.h"

namespace lp {
namespace {
Box rotateBox(Box b, int n) {
    for (int i = 0; i < (n & 3); ++i)
        b = {1 - b.b, b.l, 1 - b.t, b.r};
    return b;
}
// Track the part of the original page left after any sequence of crops
// and quarter turns. Rendering and hit testing use inverse mappings.
struct PageMap {
    Box area{0, 0, 1, 1};
    int turns{};
    explicit PageMap(const ViewWindow& view) {
        int w = view.content->width, h = view.content->height;
        for (auto& t : view.transforms) {
            if (t.turns) {
                turns = (turns + t.turns + 4) % 4;
                std::swap(w, h);
            } else {
                area = original({float(t.x) / w, float(t.y) / h, float(t.x + t.w) / w, float(t.y + t.h) / h});
                w = t.w;
                h = t.h;
            }
        }
    }
    Box original(Box rect) const {
        auto b = rotateBox(rect, 4 - turns);
        float w = area.r - area.l, h = area.b - area.t;
        return {std::clamp(area.l + b.l * w, 0.f, 1.f), std::clamp(area.t + b.t * h, 0.f, 1.f),
                std::clamp(area.l + b.r * w, 0.f, 1.f), std::clamp(area.t + b.b * h, 0.f, 1.f)};
    }
    bool visible(Box& box) const {
        float w = area.r - area.l, h = area.b - area.t;
        if (w <= 0 || h <= 0) return false;
        // Keep a cropped-out word out of Ctrl+A, including partially hidden words.
        if (box.l < area.l || box.r > area.r || box.t < area.t || box.b > area.b) return false;
        box = rotateBox(
            {(box.l - area.l) / w, (box.t - area.t) / h, (box.r - area.l) / w, (box.b - area.t) / h}, turns);
        return true;
    }
};
RECT screenBox(Box b, RECT image) {
    float w = float(image.right - image.left), h = float(image.bottom - image.top);
    return {image.left + LONG(b.l * w), image.top + LONG(b.t * h), image.left + LONG(std::ceil(b.r * w)),
            image.top + LONG(std::ceil(b.b * h))};
}
} // namespace

void ViewWindow::resetTile() {
    KillTimer(window, Sharpen);
    tile.reset();
    tileReady = false;
}
bool ViewWindow::needsTile() const {
    if (!picture() || (kind() != Kind::pdf && !sourceDetail())) return false;
    int w = imageRect.right - imageRect.left, h = imageRect.bottom - imageRect.top;
    int bw = content->bitmap->GetWidth(), bh = content->bitmap->GetHeight();
    // Even a reduction can soften text. Re-render after the gesture settles.
    return (content->directPdf || kind() == Kind::svg) ? (w != bw || h != bh) : (w > bw || h > bh);
}
void ViewWindow::scheduleTile() {
    if (tile && EqualRect(&tile->target, &imageRect) && EqualRect(&tile->viewport, &body)) return;
    bool needed = needsTile();
    if (!tile && !needed) return;
    resetTile();
    if (!drag && !inMove && needed) SetTimer(window, Sharpen, 60, nullptr);
}
void ViewWindow::requestTile() {
    if (drag || inMove || tile || !needsTile()) return;
    RECT visible{};
    if (!IntersectRect(&visible, &body, &imageRect)) return;
    float w = float(imageRect.right - imageRect.left), h = float(imageRect.bottom - imageRect.top);
    if (w <= 0 || h <= 0) return;
    PageMap map(*this);
    auto task = std::make_shared<Task>();
    task->type = Task::detail;
    task->target = imageRect;
    task->viewport = body;
    task->turns = unsigned(map.turns);
    task->source = map.original({(visible.left - imageRect.left) / w, (visible.top - imageRect.top) / h,
                                 (visible.right - imageRect.left) / w, (visible.bottom - imageRect.top) / h});
    auto dx = visible.right - visible.left, dy = visible.bottom - visible.top;
    double factor = std::min(1., std::sqrt(double(maxDetailPixels) / (double(dx) * dy)));
    task->w = std::max(1u, unsigned(dx * factor));
    task->h = std::max(1u, unsigned(dy * factor));
    if (task->turns & 1) std::swap(task->w, task->h);
    tile = task;
    tileReady = false;
    Request job{window, serial, path(), page, true};
    job.task = task;
    loader.submit(std::move(job));
}
void ViewWindow::stopReading() {
    if (selecting && GetCapture() == window) ReleaseCapture();
    textLayer.reset();
    reading = layerReady = selecting = selectAll = false;
    firstWord = lastWord = linkDown = -1;
}
void ViewWindow::startReading(bool ocr) {
    if (!picture() || animated()) return;
    stopSlide();
    firstWord = lastWord = linkDown = -1;
    reading = true;
    layerReady = false;
    pickingSubject = drawing = false;
    auto task = std::make_shared<Task>();
    task->type = kind() == Kind::pdf && !ocr ? Task::pdfText : Task::ocrText;
    if (task->type == Task::ocrText) {
        auto& pictureData = *content->bitmap;
        auto dimensions = bounded(pictureData.GetWidth(), pictureData.GetHeight(), 2400);
        auto original = content->directPdf ? pdfInk : Extent{content->width, content->height};
        auto size = bounded(original.w, original.h, 2400);
        if ((content->directPdf || content->previewOnly) &&
            (pictureData.GetWidth() < size.w || pictureData.GetHeight() < size.h)) {
            // Keep OCR independent of the size of the preview window.
            PageMap map(*this);
            task->source = map.area;
            task->turns = unsigned(map.turns);
            double k = std::min(1., std::sqrt(double(maxDetailPixels) / (double(size.w) * size.h)));
            task->w = std::max(1u, unsigned(size.w * k));
            task->h = std::max(1u, unsigned(size.h * k));
            if (task->turns & 1) std::swap(task->w, task->h);
        } else if (dimensions.w == pictureData.GetWidth() && dimensions.h == pictureData.GetHeight())
            captureText(pictureData, *task);
        else {
            Gdiplus::Bitmap scaled(dimensions.w, dimensions.h, PixelFormat32bppPARGB);
            {
                Gdiplus::Graphics canvas(&scaled);
                canvas.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
                canvas.DrawImage(&pictureData, 0, 0, int(dimensions.w), int(dimensions.h));
            }
            captureText(scaled, *task);
        }
        if (textLayer) task->layer.links = std::move(textLayer->layer.links);
    }
    note = tr(L"Reading text…", L"Leyendo texto…");
    textLayer = task;
    Request job{window, serial, path(), page, true};
    job.task = std::move(task);
    loader.submit(std::move(job));
    controls();
}
void ViewWindow::textReady() {
    auto& data = textLayer->layer;
    if (textLayer->type == Task::pdfText) {
        PageMap map(*this);
        auto crop = [&](auto& list) {
            list.erase(
                std::remove_if(list.begin(), list.end(), [&](auto& entry) { return !map.visible(entry.box); }),
                list.end());
        };
        crop(data.words);
        crop(data.links);
        if (data.words.empty()) {
            startReading(true);
            return;
        }
    }
    layerReady = true;
    note = data.words.empty() ? tr(L"No text detected", L"No se detectó texto")
           : data.ocr
               ? tr(L"OCR · Drag to select · Ctrl+C", L"OCR · Arrastra para seleccionar · Ctrl+C")
               : tr(L"Select text · Ctrl+C · Click a link", L"Selecciona texto · Ctrl+C · Clic en enlace");
    if (findEdit) runFind(0);
    if (selectAll) {
        firstWord = 0;
        lastWord = int(data.words.size()) - 1;
        selectAll = false;
    }
    controls();
}
int ViewWindow::wordAt(POINT p, bool nearest) const {
    if (!layerReady) return -1;
    int best = -1;
    auto distance = nearest ? 1.e20 : double(px(5) * px(5) + 1);
    int i = 0;
    for (auto& word : textLayer->layer.words) {
        auto r = screenBox(word.box, imageRect);
        double dx = std::max({r.left - p.x, 0L, p.x - r.right}),
               dy = std::max({r.top - p.y, 0L, p.y - r.bottom});
        if (double d = dx * dx + dy * dy; d < distance) {
            best = i;
            distance = d;
        }
        ++i;
    }
    return best;
}
int ViewWindow::linkAt(POINT p) const {
    if (!layerReady || !PtInRect(&body, p)) return -1;
    int i = 0;
    for (auto& link : textLayer->layer.links) {
        auto r = screenBox(link.box, imageRect);
        if (PtInRect(&r, p)) return i;
        ++i;
    }
    return -1;
}
void ViewWindow::readClick(POINT p) {
    if (!layerReady) return;
    selectStart = p;
    linkDown = linkAt(p);
    firstWord = lastWord = wordAt(p);
    selecting = true;
    SetCapture(window);
    InvalidateRect(window, &body, FALSE);
}
void ViewWindow::readRelease(POINT p) {
    selecting = false;
    if (!layerReady || linkDown < 0 || linkAt(p) != linkDown || std::abs(p.x - selectStart.x) > px(4) ||
        std::abs(p.y - selectStart.y) > px(4))
        return;
    auto link = textLayer->layer.links[linkDown];
    linkDown = -1;
    if (link.page >= 0 && unsigned(link.page) < pageCount)
        filePage(link.page - int(page));
    else if (webAddress(link.url)) {
        auto question =
            Path(tr(L"Open this link in your browser?\n\n", L"¿Abrir este enlace en el navegador?\n\n")) +
            link.url;
        if (MessageBoxW(window, question.c_str(), L"Light Preview",
                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
            ShellExecuteW(window, L"open", link.url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}
void ViewWindow::copySelection() {
    if (!layerReady) return;
    const auto& data = textLayer->layer;
    if (firstWord < 0 || lastWord < 0) {
        note = tr(L"Select text first · Ctrl+A for all", L"Selecciona texto · Ctrl+A para todo");
    } else
        note = copyText(window, data.selected(firstWord, lastWord))
                   ? tr(L"Text copied", L"Texto copiado")
                   : tr(L"Could not copy", L"No se pudo copiar");
    controls();
}
void ViewWindow::drawReading(Gdiplus::Graphics& g) {
    if (!layerReady) return;
    Gdiplus::SolidBrush inkBrush(Gdiplus::Color(95, 59, 139, 245));
    Gdiplus::Pen underline(Gdiplus::Color(225, 40, 120, 230), float(px(2)));
    auto& data = textLayer->layer;
    for (auto& link : data.links) {
        auto r = screenBox(link.box, imageRect);
        g.DrawLine(&underline, int(r.left), int(r.bottom), int(r.right), int(r.bottom));
    }
    if (firstWord < 0 || lastWord < 0) return;
    for (int i = std::min(firstWord, lastWord); i <= std::max(firstWord, lastWord); ++i) {
        auto r = screenBox(data.words[i].box, imageRect);
        g.FillRectangle(&inkBrush, int(r.left), int(r.top), int(r.right - r.left), int(r.bottom - r.top));
    }
}
} // namespace lp
