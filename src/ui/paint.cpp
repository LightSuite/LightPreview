#include "view.h"
#include <dwmapi.h>
#include <uxtheme.h>

namespace lp {
using namespace Gdiplus;
namespace {
void fill(HDC dc, RECT r, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
void label(HDC dc, HFONT font, COLORREF c, RECT r, const Path& value, UINT align = DT_CENTER) {
    if (r.right <= r.left) return;
    auto old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    DrawTextW(dc, value.c_str(), -1, &r, align | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old);
}
Path clockText(double seconds) {
    int t = int(std::clamp(seconds, 0., 359999.));
    if (t >= 3600) return format(L"%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
    return format(L"%d:%02d", t / 60, t % 60);
}
} // namespace

ViewWindow::~ViewWindow() {
    for (auto f : {normal, bold, heading, symbol, mono})
        DeleteObject(f);
    DeleteObject(paperBrush);
}
void ViewWindow::fonts() {
    auto make = [&](HFONT& dest, const wchar_t* family, int size, int weight = FW_NORMAL) {
        HFONT old = dest;
        dest = CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, family);
        if (&dest == &mono && edit) SendMessageW(edit, WM_SETFONT, WPARAM(dest), TRUE);
        if (old) DeleteObject(old);
    };
    make(normal, L"Segoe UI", 13);
    make(bold, L"Segoe UI", 14, FW_SEMIBOLD);
    make(heading, L"Segoe UI", 23, FW_SEMIBOLD);
    make(symbol, L"Segoe MDL2 Assets", 16);
    make(mono, L"Consolas", int(textSize));
}
void ViewWindow::theme() {
    DWORD light = 1, n = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &n);
    dark = !light;
    BOOL useDark = dark;
    DwmSetWindowAttribute(window, 20, &useDark, sizeof(useDark));
    background = dark ? RGB(31, 33, 39) : RGB(245, 246, 249);
    paper = dark ? RGB(19, 21, 26) : RGB(255, 255, 255);
    text = dark ? RGB(241, 243, 249) : RGB(23, 30, 44);
    dim = dark ? RGB(178, 186, 201) : RGB(82, 94, 113);
    line = dark ? RGB(57, 61, 71) : RGB(218, 222, 230);
    hot = dark ? RGB(55, 60, 74) : RGB(227, 232, 241);
    accent = dark ? RGB(154, 180, 255) : RGB(39, 77, 177);
    DeleteObject(paperBrush);
    paperBrush = CreateSolidBrush(paper);
    if (edit) SetWindowTheme(edit, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    for (auto& b : buttons)
        InvalidateRect(b.window, nullptr, TRUE);
    InvalidateRect(window, nullptr, TRUE);
}

void ViewWindow::button(Command id, const wchar_t* icon, const wchar_t* tip, bool active, int size) {
    HWND child = GetDlgItem(window, id);
    if (!child) {
        child = CreateWindowW(L"BUTTON", tip, WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, window,
                              HMENU(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
        TOOLINFOW tooltipInfo{sizeof(tooltipInfo)};
        tooltipInfo.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tooltipInfo.hwnd = window;
        tooltipInfo.uId = UINT_PTR(child);
        tooltipInfo.lpszText = LPSTR_TEXTCALLBACKW;
        SendMessageW(tooltip, TTM_ADDTOOLW, 0, LPARAM(&tooltipInfo));
    } else {
        wchar_t title[192]{};
        GetWindowTextW(child, title, ARRAYSIZE(title));
        if (wcscmp(title, tip)) SetWindowTextW(child, tip);
    }
    buttons.push_back({child, id, icon, active, px(size)});
}
void ViewWindow::arrange(size_t start, int x, int y) {
    for (size_t i = start; i < buttons.size(); ++i) {
        auto& b = buttons[i];
        b.position = {x, y, x + b.width, y + px(32)};
        x += b.width + px(2);
    }
}
void ViewWindow::controls(bool headerOnly) {
    if (!window || IsIconic(window)) return;
    syncHdr();
    auto previous = std::move(buttons);
    buttons.clear();
    bool browse = count() > 1 || selection.folder;
    if (browse) {
        button(Previous, L"\xe76b", tr(L"Previous (←)", L"Anterior (←)"));
        button(Next, L"\xe76c", tr(L"Next (→)", L"Siguiente (→)"));
    }
    if (count() > 1) {
        button(Grid, L"\xe80a", tr(L"Index sheet (Ctrl+Enter)", L"Miniaturas (Ctrl+Enter)"), grid);
        if (!grid)
            button(Slides, slides ? L"\xe769" : L"\xe786", tr(L"Slideshow (F5)", L"Presentación (F5)"), slides);
    }
    arrange(0, px(8), px(7));
    auto right = buttons.size();
    if (!grid) {
        if (hasOffice)
            button(OfficeMode, preferText ? L"Office" : tr(L"Text", L"Texto"),
                   tr(L"Switch Office / text (V)", L"Alternar Office / texto (V)"), false, 68);
        if (picture() && !animated() && (count() == 1 || width() >= px(645)))
            button(ReadText, L"\xe8c1",
                   kind() == Kind::pdf ? tr(L"Text and links (T)", L"Texto y enlaces (T)")
                                       : tr(L"Recognize text (T)", L"Reconocer texto (T)"),
                   reading);
        if (picture() && !animated() && width() >= px(730)) {
            button(Rotate, L"\xe7ad", tr(L"Rotate (R / Shift+R)", L"Girar (R / Mayús+R)"));
            button(Draw, L"\xe790", tr(L"Draw (D)", L"Dibujar (D)"), drawing);
            if (!strokes.empty() || editingMarks)
                button(SelectMark, L"\xe7c9", tr(L"Edit marks (A)", L"Editar marcas (A)"), editingMarks);
        }
        if (content && !content->companion.empty())
            button(Motion, live ? L"\xe91b" : L"\xe714", tr(L"Motion photo (L)", L"Foto en movimiento (L)"),
                   live);
        if (media() && !live && duration() > 0)
            button(Trim, L"\xe8c6", tr(L"Trim (T)", L"Recortar (T)"), trimming);
        if (!saving && (picture() || trimming))
            button(Export, L"\xe74e", tr(L"Save copy (Ctrl+S)", L"Guardar copia (Ctrl+S)"));
        if (content && !selection.temporary && localPath(path()) && canOpen(path()) && width() > px(620)) {
            auto hint = content->openLabel.empty()
                            ? tr(L"Open in default app", L"Abrir con la aplicación predeterminada")
                            : content->openLabel.c_str();
            // The registered application's name arrives asynchronously. Reserve its
            // space up front so the other buttons don't jump after the first paint.
            bool wide = width() >= px(840);
            int openWidth = wide ? std::clamp(MulDiv(width(), 96, dpi) / 5, 168, 216) : 64;
            button(Open, wide && !content->openLabel.empty() ? hint : tr(L"Open", L"Abrir"), hint, false,
                   openWidth);
        }
        if (content && !selection.temporary && localPath(path()) && kind() != Kind::folder &&
            width() >= px(700))
            button(Share, L"\xe72d", tr(L"Share", L"Compartir"));
    }
    button(Full, full ? L"\xe73f" : L"\xe740", tr(L"Full screen (F11)", L"Pantalla completa (F11)"), full);
    button(Menu, L"\xe712", tr(L"More options", L"Más opciones"));
    int x = width() - px(8);
    for (size_t i = right; i < buttons.size(); ++i)
        x -= buttons[i].width + px(2);
    arrange(right, x, px(7));
    auto bottom = buttons.size();
    if (media() && player.engine) {
        button(Play, player.engine->IsPaused() ? L"\xe768" : L"\xe769",
               tr(L"Play / Pause (K)", L"Reproducir / Pausar (K)"));
        button(Mute, player.muted ? L"\xe74f" : L"\xe767", tr(L"Mute (M)", L"Silencio (M)"), player.muted);
        arrange(bottom, px(8), body.bottom + px(6));
    } else if (content && !grid) {
        if (animated())
            button(Play, pausedGif ? L"\xe768" : L"\xe769",
                   tr(L"Play / Pause (K)", L"Reproducir / Pausar (K)"));
        if (content->pages > 1) {
            if (kind() == Kind::pdf)
                button(PageStrip, L"\xe8a1", tr(L"Page thumbnails (B)", L"Miniaturas de páginas (B)"), strip);
            button(BackPage, L"\xe70e", tr(L"Previous page (PgUp)", L"Página anterior (Re Pág)"));
            auto hint = format(tr(L"Next page (PgDn) · %u / %u", L"Página siguiente (Av Pág) · %u / %u"),
                               page + 1, content->pages);
            button(ForwardPage, L"\xe70d", hint.c_str());
        }
        if (drawing || !strokes.empty() || !changes.empty())
            button(Undo, L"\xe7a7", tr(L"Undo (Ctrl+Z)", L"Deshacer (Ctrl+Z)"));
        // The text control can be ready before its parent is first shown.
        if (picture() || (edit && (GetWindowLongPtrW(edit, GWL_STYLE) & WS_VISIBLE))) {
            button(Smaller, L"\xe738", tr(L"Zoom out (−)", L"Alejar (−)"));
            double ratio = picture() ? zoom * fitScale() : zoom;
            if (picture() && content->previewOnly && !sourceDetail())
                ratio *= double(content->bitmap->GetWidth()) / content->width;
            if (kind() == Kind::pdf && picture()) {
                button(FitWidth, tr(L"Width", L"Ancho"), tr(L"Fit width (W)", L"Ajustar al ancho (W)"),
                       preferred.fitWidth != 0, 66);
                ratio *= content->pdfScale * 96. / dpi;
            }
            auto pct = picture() ? format(L"%d%%", int(ratio * 100 + .5)) : format(L"%d px", int(textSize));
            button(Fit, pct.c_str(), tr(L"Fit (0)", L"Ajustar (0)"), false, 60);
            button(Larger, L"\xe710", tr(L"Zoom in (+)", L"Acercar (+)"));
        }
        x = width() - px(8);
        for (size_t i = bottom; i < buttons.size(); ++i)
            x -= buttons[i].width + px(2);
        arrange(bottom, x, body.bottom + px(6));
    }
    // A page turn usually changes only the counter. Avoid moving and
    // repainting every child window when its geometry and glyph are stable.
    for (auto& b : buttons) {
        auto it = std::find_if(previous.begin(), previous.end(), [&](auto& c) { return b.window == c.window; });
        if (it == previous.end() || !EqualRect(&b.position, &it->position))
            SetWindowPos(b.window, nullptr, b.position.left, b.position.top, b.width, px(32),
                         SWP_SHOWWINDOW | SWP_NOZORDER | SWP_NOACTIVATE);
        else if (b.active == it->active && b.hint == it->hint)
            continue;
        InvalidateRect(b.window, nullptr, TRUE);
    }
    for (auto& b : previous)
        if (std::none_of(buttons.begin(), buttons.end(), [&](auto& c) { return b.window == c.window; }))
            ShowWindow(b.window, SW_HIDE);
    RECT header{0, 0, width(), body.top};
    InvalidateRect(window, headerOnly ? &header : nullptr, FALSE);
}

void ViewWindow::layout() {
    bool anchor = preferred.fitWidth && picture() && pageWidth() > 0;
    double fromTop = anchor ? double(body.top - imageRect.top) / pageWidth() : 0.;
    RECT r{};
    GetClientRect(window, &r);
    body = {0, px(findEdit ? 84 : 46), r.right, std::max<LONG>(px(47), r.bottom - px(44))};
    if (findEdit) layoutFind();
    if (anchor) {
        alignPage();
        panY -= int(std::lround(std::max(0., fromTop) * pageWidth()));
        imageBounds();
    }
    if (edit)
        MoveWindow(edit, px(18), body.top + px(12), std::max(1, width() - px(28)),
                   std::max(1, height() - px(24)), TRUE);
    MoveWindow(officeHost, 0, body.top, width(), height(), TRUE);
    if (hasOffice) loader.resize();
    MoveWindow(video, 0, body.top, width(), height(), TRUE);
    timeline = {px(151), body.bottom + px(20), width() - px(84), body.bottom + px(24)};
    player.resize(video, full || preferred.width || IsZoomed(window));
    controls();
}
void ViewWindow::drawButton(DRAWITEMSTRUCT& item) {
    if (item.CtlID >= 503 && item.CtlID <= 505) {
        fill(item.hDC, item.rcItem, item.itemState & ODS_SELECTED ? hot : background);
        label(item.hDC, symbol, text, item.rcItem,
              item.CtlID == 503   ? L"\xe70e"
              : item.CtlID == 504 ? L"\xe70d"
                                  : L"\xe711");
        if (item.itemState & ODS_FOCUS) DrawFocusRect(item.hDC, &item.rcItem);
        return;
    }
    for (auto& b : buttons)
        if (b.window == item.hwndItem) {
            POINT p{};
            GetCursorPos(&p);
            ScreenToClient(b.window, &p);
            bool hover = PtInRect(&item.rcItem, p) || (item.itemState & ODS_SELECTED);
            fill(item.hDC, item.rcItem, background);
            if (hover || b.active) {
                auto brush = SelectObject(item.hDC, GetStockObject(DC_BRUSH));
                auto pen = SelectObject(item.hDC, GetStockObject(NULL_PEN));
                SetDCBrushColor(item.hDC, b.active ? accent : hot);
                RoundRect(item.hDC, 0, 0, item.rcItem.right, item.rcItem.bottom, px(10), px(10));
                SelectObject(item.hDC, pen);
                SelectObject(item.hDC, brush);
            }
            label(item.hDC, b.hint.size() > 1 ? bold : symbol, b.active ? paper : text, item.rcItem, b.hint);
            if (item.itemState & ODS_FOCUS) DrawFocusRect(item.hDC, &item.rcItem);
            break;
        }
}
RECT ViewWindow::cellRect(int n) const {
    int cols = std::max(1, columns());
    int rows = std::max(1, (std::min(gridSize, count() - pageBase) + cols - 1) / cols);
    int w = (width() - px(16)) / cols, h = (height() - px(16)) / rows;
    int x = px(8) + w * (n % cols), y = body.top + px(8) + h * (n / cols);
    return {x + px(3), y + px(3), x + w - px(3), y + h - px(3)};
}
void ViewWindow::drawGrid(HDC dc) {
    for (int i = 0; i < gridSize && pageBase + i < count(); ++i) {
        auto box = cellRect(i);
        auto pathName = basename(selection.files[pageBase + i]);
        bool selected = selection.index == pageBase + i;
        if (selected) {
            fill(dc, box, accent);
            InflateRect(&box, -px(2), -px(2));
        }
        fill(dc, box, selected ? hot : paper);
        InflateRect(&box, -px(6), -px(5));
        RECT r = box;
        r.top = r.bottom - px(22);
        label(dc, normal, text, r, Path(pathName));
        box.bottom = r.top - px(4);
        if (thumbs[i] && thumbs[i]->bitmap) {
            auto& pic = *thumbs[i]->bitmap;
            double scale = std::min(double(box.right - box.left) / pic.GetWidth(),
                                    double(box.bottom - box.top) / pic.GetHeight());
            int w = int(pic.GetWidth() * scale), h = int(pic.GetHeight() * scale);
            Graphics g(dc);
            g.DrawImage(&pic, (box.right + box.left - w) / 2, (box.bottom + box.top - h) / 2, w, h);
        } else if (thumbs[i] && !thumbs[i]->text.empty()) {
            InflateRect(&box, -px(8), -px(8));
            auto font = SelectObject(dc, normal);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, dim);
            DrawTextW(dc, thumbs[i]->text.c_str(), -1, &box,
                      DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
            SelectObject(dc, font);
        } else if (thumbs[i]) {
            auto kind = thumbs[i]->kind;
            auto top = box;
            top.bottom = (box.top + box.bottom) / 2;
            top.top = top.bottom - px(22);
            label(dc, symbol, accent, top,
                  kind == Kind::folder                         ? L"\xe8b7"
                  : kind == Kind::media                        ? L"\xe8d6"
                  : kind == Kind::archive                      ? L"\xf012"
                  : kind == Kind::office || kind == Kind::text ? L"\xe8a5"
                                                               : L"\xe7c3");
            auto ext = extension(pathName);
            CharUpperBuffW(ext.data(), DWORD(ext.size()));
            label(dc, bold, dim, {box.left, top.bottom, box.right, top.bottom + px(22)}, ext);
        } else
            label(dc, bold, dim, box, L"…");
    }
}
void ViewWindow::syncHdr() {
    bool show = false;
    if (picture() && !content->linear.empty() && !reading && !drawing && strokes.empty() &&
        GetForegroundWindow() == window && width() > 0 && height() > 0) {
        auto screen = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
        if (monitor != screen) {
            monitor = screen;
            canHdr = hdrDisplay(screen);
        }
        if (canHdr) {
            if (!hdrHost)
                hdrHost = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_DISABLED | SS_OWNERDRAW, 0, body.top,
                                        width(), height(), window, nullptr, GetModuleHandleW(nullptr), nullptr);
            else
                MoveWindow(hdrHost, 0, body.top, width(), height(), FALSE);
            if (hdrHost && (hdr || hdr.init(hdrHost, *content))) {
                imageBounds();
                show = hdr.present(body, imageRect);
            }
            if (!show) canHdr = false;
        }
    }
    if (show)
        ShowWindow(hdrHost, SW_SHOWNA);
    else if (hdrHost) {
        hdr = HdrView{};
        DestroyWindow(hdrHost);
        hdrHost = nullptr;
        InvalidateRect(window, &body, FALSE);
    }
}

double ViewWindow::fitScale() const {
    auto size = displayExtent();
    double horizontal = double(std::max(pageWidth(), 1)) / size.w;
    if (preferred.fitWidth && kind() == Kind::pdf) return horizontal;
    double scale = std::min(horizontal, double(std::max(height(), 1)) / size.h);
    return kind() == Kind::image ? std::min(1., scale) : scale;
}

void ViewWindow::imageBounds() {
    auto [w, h] = displayExtent();
    double scale = fitScale() * zoom;
    int dw = std::max(1, int(std::lround(w * scale))), dh = std::max(1, int(std::lround(h * scale)));
    int maxX = std::max(0, (dw - pageWidth()) / 2), maxY = std::max(0, (dh - height()) / 2);
    panX = std::clamp(panX, -maxX, maxX);
    if (preferred.fitWidth && kind() == Kind::pdf) {
        int top = (dh - height()) / 2;
        int pageRange = page + 1 < pageCount ? dh + px(10) - 1 : std::max(0, dh - height());
        panY = std::clamp(panY, top - pageRange, top);
    } else
        panY = std::clamp(panY, -maxY, maxY);
    int x = (pageWidth() - dw) / 2 + panX, y = body.top + (height() - dh) / 2 + panY;
    imageRect = {x, y, x + dw, y + dh};
}

void ViewWindow::paintImage(Graphics& g) {
    imageBounds();
    auto& pic = *content->bitmap;
    int w = int(pic.GetWidth()), h = int(pic.GetHeight());
    int x = imageRect.left, y = imageRect.top, dw = imageRect.right - x, dh = imageRect.bottom - y;
    g.SetClip(Rect(0, body.top, width(), height()));
    g.SetInterpolationMode(drag || animated() || (dw * 3 >= w && dh * 3 >= h)
                               ? InterpolationModeBilinear
                               : InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    ImageAttributes attrs;
    attrs.SetWrapMode(WrapModeTileFlipXY);
    scheduleTile();
    if (tileReady && tile && tile->image) {
        RECT r{};
        if (IntersectRect(&r, &imageRect, &body))
            g.DrawImage(tile->image.get(), int(r.left), int(r.top), int(r.right - r.left),
                        int(r.bottom - r.top));
    } else if (dw == w && dh == h && kind() == Kind::image) {
        // At 1:1 even an integer pan can pick up neighboring samples when
        // GDI+ clips a large interpolated image. Copy the exact visible rect.
        RECT r{};
        if (IntersectRect(&r, &imageRect, &body)) {
            g.SetInterpolationMode(InterpolationModeNearestNeighbor);
            Rect dst(r.left, r.top, r.right - r.left, r.bottom - r.top);
            g.DrawImage(&pic, dst, dst.X - x, dst.Y - y, dst.Width, dst.Height, UnitPixel);
        }
    } else
        g.DrawImage(&pic, Rect(x, y, dw, dh), 0, 0, w, h, UnitPixel, &attrs);
    drawReading(g);
    if (!strokes.empty()) {
        auto state = g.Save();
        g.SetClip(Rect(x, y, dw, dh), CombineModeIntersect);
        g.TranslateTransform(float(x), float(y));
        auto inkSize = canvas();
        g.ScaleTransform(float(dw) / inkSize.w, float(dh) / inkSize.h);
        drawStrokes(g, strokes);
        g.Restore(state);
        drawSelection(g);
    }
}

// Decoded JPEGs and white-backed PDF pages are opaque. Stretch their
// native pixels once with GDI without blending a full ARGB surface.
static bool blitPreview(HDC dc, Gdiplus::Bitmap& pic, RECT body, RECT dst) {
    int w = pic.GetWidth(), h = pic.GetHeight();
    int dw = dst.right - dst.left, dh = dst.bottom - dst.top;
    if (dw > 2 * w || dh > 2 * h) return false;
    auto format = pic.GetPixelFormat();
    if (format != PixelFormat24bppRGB && format != PixelFormat32bppPARGB) return false;
    BitmapData data{};
    Rect box(0, 0, w, h);
    if (pic.LockBits(&box, ImageLockModeRead, format, &data) != Ok) return false;
    BITMAPINFO info{};
    auto& header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biWidth = w;
    header.biHeight = -h;
    header.biPlanes = 1;
    header.biBitCount = format == PixelFormat24bppRGB ? 24 : 32;
    bool ok = false;
    if (data.Stride == ((w * header.biBitCount + 31) / 32) * 4) {
        int state = SaveDC(dc);
        if (state) {
            IntersectClipRect(dc, body.left, body.top, body.right, body.bottom);
            SetStretchBltMode(dc, HALFTONE);
            SetBrushOrgEx(dc, 0, 0, nullptr);
            int n = StretchDIBits(dc, dst.left, dst.top, dw, dh, 0, 0, w, h, data.Scan0, &info, DIB_RGB_COLORS,
                                  SRCCOPY);
            ok = n > 0;
            RestoreDC(dc, state);
        }
    }
    pic.UnlockBits(&data);
    return ok;
}
void ViewWindow::paint(HDC dest, RECT dirty) {
    RECT client{};
    GetClientRect(window, &client);
    if (IsRectEmpty(&client)) return;
    int w = dirty.right - dirty.left, h = dirty.bottom - dirty.top;
    if (w < 1 || h < 1) return;
    HDC dc = CreateCompatibleDC(dest);
    HBITMAP backing = CreateCompatibleBitmap(dest, w, h);
    auto old = SelectObject(dc, backing);
    SetViewportOrgEx(dc, -dirty.left, -dirty.top, nullptr);
    fill(dc, client, background);
    int left = px(16), right = width() - px(16), end = right;
    for (auto& b : buttons) {
        RECT box;
        GetWindowRect(b.window, &box);
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&box), 2);
        if (box.top >= body.bottom)
            end = std::min(end, int(box.left) - px(6));
        else if (b.id >= Previous && b.id <= Slides)
            left = box.right + px(10);
        else
            right = std::min(right, int(box.left) - px(10));
    }
    Path title = grid ? tr(L"Index sheet", L"Miniaturas") : Path(basename(path()));
    if (trimming) title = tr(L"Drag the yellow handles", L"Arrastra los extremos amarillos");
    if (count() > 1) title = format(L"%d / %d     ", selection.index + 1, count()) + title;
    label(dc, bold, text, {left, 0, right, px(46)}, title, DT_LEFT);
    fill(dc, {0, body.top - 1, width(), body.top}, line);
    fill(dc, {0, body.bottom, width(), body.bottom + 1}, line);
    RECT intersection;
    if (!(holdFrame && !content) && IntersectRect(&intersection, &dirty, &body)) {
        fill(dc, body, grid ? background : paper);
        if (grid)
            drawGrid(dc);
        else if (media() && content->bitmap && !live && !hasVideo && !error) {
            auto& cover = *content->bitmap;
            double s = std::min({1., double(width() - px(80)) / cover.GetWidth(),
                                 double(height() - px(60)) / cover.GetHeight()});
            int cw = int(cover.GetWidth() * s), ch = int(cover.GetHeight() * s);
            Graphics g(dc);
            g.DrawImage(&cover, (width() - cw) / 2, body.top + (height() - ch) / 2, cw, ch);
        } else if (picture()) {
            bool blitted = strip && kind() == Kind::pdf && dirty.left >= pageWidth();
            if (!blitted && strokes.empty() && !drawing && !reading &&
                ((content->previewOnly && content->bitmap->GetPixelFormat() == PixelFormat24bppRGB) ||
                 kind() == Kind::pdf)) {
                imageBounds();
                scheduleTile();
                if (tileReady && tile && tile->image) {
                    RECT area{};
                    if (IntersectRect(&area, &body, &imageRect))
                        blitted = blitPreview(dc, *tile->image, body, area);
                } else if (kind() == Kind::pdf ||
                           imageRect.right - imageRect.left <= int(content->bitmap->GetWidth()))
                    blitted = blitPreview(dc, *content->bitmap, body, imageRect);
            }
            if (!blitted) {
                Graphics g(dc);
                paintImage(g);
            }
            if (kind() == Kind::pdf) pageExtras(dc);
        } else if (!IsWindowVisible(edit) && !IsWindowVisible(video)) {
            int y = body.top + height() / 2;
            RECT box = {px(18), y - px(84), width() - px(18), y - px(28)};
            HFONT big = CreateFontW(-px(44), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                                    L"Segoe MDL2 Assets");
            label(dc, big, accent, box, media() && !error ? L"\xe8d6" : L"\xe8a5");
            DeleteObject(big);
            label(dc, heading, text, {box.left, y - px(19), box.right, y + px(19)}, Path(basename(path())));
            Path hint = content ? (content->note.empty() ? content->detail : content->note)
                                : tr(L"Loading…", L"Cargando…");
            label(dc, normal, dim, {box.left, y + px(23), box.right, y + px(51)}, hint);
        }
    }
    if (media() && player.engine && !saving) {
        double d = duration(), now = tracking ? scrubTime : time();
        label(dc, normal, text, {px(78), body.bottom, timeline.left, client.bottom},
              clockText(trimming ? range.start : now));
        label(dc, normal, text, {timeline.right, body.bottom, width(), client.bottom},
              clockText(trimming ? range.end : d));
        fill(dc, timeline, line);
        auto loc = [&](double t) {
            return timeline.left + int((timeline.right - timeline.left) * t / std::max(d, .001));
        };
        RECT played = timeline;
        played.right = loc(now);
        fill(dc, played, accent);
        if (trimming) {
            auto yellow = RGB(230, 163, 25);
            fill(dc, {loc(range.start), timeline.top, loc(range.end), timeline.bottom}, yellow);
            for (auto t : {range.start, range.end}) {
                int x = loc(t);
                fill(dc, {x - px(4), timeline.top - px(9), x + px(4), timeline.bottom + px(9)}, yellow);
            }
        }
        if (!peaks.empty()) {
            int middle = (timeline.top + timeline.bottom) / 2;
            int span = std::max(1L, timeline.right - timeline.left);
            int step = std::max(2, px(2));
            for (int x = 0; x < span; x += step) {
                size_t a = size_t(x) * peaks.size() / span,
                       b = std::min(peaks.size(), size_t(x + step) * peaks.size() / span);
                int level = peaks[a];
                for (size_t i = a + 1; i < b; i++)
                    level = std::max(level, int(peaks[i]));
                int bar = px(2) + MulDiv(level, px(13), 255);
                int col = timeline.left + x;
                auto inkColor = trimming && col >= loc(range.start) && col <= loc(range.end) ? RGB(230, 163, 25)
                                : col < played.right                                         ? accent
                                                                                             : dim;
                fill(dc, {col, middle - bar, col + step - 1, middle + bar}, inkColor);
            }
        }
        int cursor = loc(now);
        int tick = px(peaks.empty() ? 5 : 13);
        fill(dc, {cursor - px(2), timeline.top - tick, cursor + px(2), timeline.bottom + tick}, text);
    } else {
        Path status = note;
        if (grid)
            status = format(
                tr(L"Items %d–%d of %d  ·  Wheel to browse", L"Elementos %d–%d de %d  ·  Rueda para navegar"),
                pageBase + 1, std::min(count(), pageBase + gridSize), count());
        else if (status.empty() && content) {
            if (content->pages > 1)
                status =
                    format(tr(L"Page %u / %u    ·    ", L"Página %u / %u    ·    "), page + 1, content->pages);
            if (!content->note.empty()) status += content->note + L"    ·    ";
            status += content->detail;
        }
        if (hdrHost) status = L"HDR    ·    " + status;
        if (selection.limited) status = L"512+    ·    " + status;
        label(dc, normal, dim, {px(16), body.bottom, end, client.bottom}, status, DT_LEFT);
    }
    BitBlt(dest, dirty.left, dirty.top, w, h, dc, dirty.left, dirty.top, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(backing);
    DeleteDC(dc);
}
} // namespace lp
