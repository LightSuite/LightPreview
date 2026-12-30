#include "view.h"
#include <uxtheme.h>

namespace lp {
// Keep keyboard focus and commands in Light Preview. Forward only scrolling
// to the Office surface. Absorb unhandled wheel messages at its parent so
// DefWindowProc cannot feed them back into our main window.
static LRESULT CALLBACK officeSurface(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_MOUSEWHEEL) return 0;
    return DefSubclassProc(hwnd, msg, w, l);
}
static void scrollOffice(HWND host, int delta) {
    RECT r{};
    if (!GetClientRect(host, &r)) return;
    POINT center{r.right / 2, r.bottom / 2};
    ClientToScreen(host, &center);
    HWND current = host;
    for (int i = 0; i < 16; ++i) {
        POINT pt = center;
        ScreenToClient(current, &pt);
        HWND child = ChildWindowFromPointEx(current, pt, CWP_SKIPINVISIBLE);
        if (!child || child == current) break;
        current = child;
    }
    if (IsChild(host, current))
        PostMessageW(current, WM_MOUSEWHEEL, MAKEWPARAM(0, delta), MAKELPARAM(center.x, center.y));
}

void ViewWindow::createTextView() {
    edit = CreateWindowExW(0, L"EDIT", L"",
                           WS_CHILD | ES_MULTILINE | ES_READONLY | ES_NOHIDESEL | WS_VSCROLL | ES_AUTOVSCROLL |
                               WS_HSCROLL | ES_AUTOHSCROLL,
                           px(18), body.top + px(12), std::max(1, width() - px(28)),
                           std::max(1, height() - px(24)), window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!edit) return;
    SendMessageW(edit, EM_SETLIMITTEXT, maxText * 2, 0);
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(6, 6));
    SendMessageW(edit, WM_SETFONT, WPARAM(mono), FALSE);
    SetWindowTheme(edit, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
}
void ViewWindow::init() {
    dpi = GetDpiForWindow(window);
    auto module = GetModuleHandleW(nullptr);
    officeHost = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_CLIPCHILDREN | WS_DISABLED, 0, 0, 0, 0, window,
                               nullptr, module, nullptr);
    if (officeHost && !SetWindowSubclass(officeHost, officeSurface, 1, 0)) {
        DestroyWindow(officeHost);
        officeHost = nullptr;
    }
    // Let the worker decode during child window creation, font setup and non-client painting.
    RECT initial{};
    GetClientRect(window, &initial);
    body = {0, px(46), initial.right, std::max<LONG>(px(47), initial.bottom - px(44))};
    loader.reset(++serial);
    loader.submit(fileRequest());
    video = CreateWindowW(L"STATIC", L"", WS_CHILD | SS_BLACKRECT | WS_DISABLED, 0, 0, 0, 0, window, nullptr,
                          module, nullptr);
    tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                              0, 0, 0, 0, window, nullptr, module, nullptr);
    SendMessageW(tooltip, TTM_SETDELAYTIME, TTDT_INITIAL, 300);
    DragAcceptFiles(window, TRUE);
    fonts();
    theme();
    if (classify(path()) == Kind::text) createTextView();
    layout();
}
void ViewWindow::present() {
    if (!opening) return;
    opening = false;
    KillTimer(window, FirstShow);
    // An async launch must not pull the user back to a list they've already left.
    if (owner && GetAncestor(GetForegroundWindow(), GA_ROOT) != owner) {
        PostMessageW(window, WM_CLOSE, 0, 0);
        return;
    }
    prepareTransition();
    // ShowWindow may send WM_SIZE synchronously. Never save the automatic bounds.
    adjusting = true;
    ShowWindow(window, !full && preferred.maximized ? SW_SHOWMAXIMIZED : SW_SHOW);
    observeSize();
    adjusting = false;
    SetForegroundWindow(window);
    RedrawWindow(window, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
    startTransition();
}
void ViewWindow::setFull(bool enable) {
    if (enable == full) return;
    adjusting = true;
    full = enable;
    RECT r{};
    if (full) {
        if (IsZoomed(window)) ShowWindow(window, SW_RESTORE);
        GetWindowRect(window, &oldRect);
        oldStyle = GetWindowLongPtrW(window, GWL_STYLE);
        MONITORINFO display{sizeof(display)};
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &display);
        r = display.rcMonitor;
        SetWindowLongPtrW(window, GWL_STYLE, (oldStyle & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
    } else {
        r = oldRect;
        SetWindowLongPtrW(window, GWL_STYLE, oldStyle);
    }
    SetWindowPos(window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
    adjusting = false;
    if (!full) applySize();
    controls();
}
void ViewWindow::startText(POINT p) {
    if (caption || (captionMark < 0 && strokes.size() >= 1024)) return;
    float scale = float(canvas().w) / std::max(1L, imageRect.right - imageRect.left);
    captionOrigin = Gdiplus::PointF((p.x - imageRect.left) * scale, (p.y - imageRect.top) * scale);
    captionSize = px(22) * scale;
    int w = std::min(width(), px(320)), h = std::min(height(), px(94));
    caption = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                              WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_WANTRETURN | ES_AUTOHSCROLL |
                                  ES_AUTOVSCROLL | WS_VSCROLL,
                              std::min(int(p.x), width() - w), std::min(int(p.y), int(body.bottom) - h), w, h,
                              window, HMENU(501), GetModuleHandleW(nullptr), nullptr);
    if (caption) {
        SendMessageW(caption, WM_SETFONT, WPARAM(heading), TRUE);
        SendMessageW(caption, EM_SETLIMITTEXT, 512, 0);
        if (captionMark >= 0) {
            SetWindowTextW(caption, strokes[captionMark].caption->value.c_str());
            SendMessageW(caption, EM_SETSEL, 0, -1);
        }
        SetFocus(caption);
    }
}

void ViewWindow::endText(bool accept) {
    HWND field = caption;
    if (!field) return;
    caption = nullptr;
    wchar_t value[513]{};
    int length = GetWindowTextW(field, value, ARRAYSIZE(value));
    DestroyWindow(field);
    int existing = captionMark;
    captionMark = -1;
    if (!accept || !length || !picture() || (existing >= 0 && size_t(existing) >= strokes.size())) return;
    Stroke label = existing >= 0 ? strokes[existing] : Stroke{{}, ink, 1.f, Tool::text};
    CaptionStyle style = label.caption ? *label.caption : CaptionStyle{};
    style.value = value;
    if (!label.caption) style.size = captionSize;
    if (!makeCaption(label, std::move(style), captionOrigin)) return;
    if (existing >= 0) {
        rememberChange(MarkChange::modify, existing);
        strokes[existing] = std::move(label);
    } else {
        rememberChange(MarkChange::add, int(strokes.size()));
        strokes.push_back(std::move(label));
    }
    InvalidateRect(window, &body, FALSE);
}
void ViewWindow::click(POINT p) {
    if (saving) return;
    SetFocus(window);
    if (picture() && kind() == Kind::pdf && PtInRect(&body, p)) {
        if (strip && p.x >= pageWidth()) {
            int dest = stripStart + (p.y - body.top) / px(150);
            if (dest < int(pageCount)) filePage(dest - int(page));
            return;
        }
        if (preferred.fitWidth && p.y >= imageRect.bottom + px(10) && page + 1 < pageCount) {
            filePage(1);
            return;
        }
    }
    if (editingMarks && picture() && PtInRect(&body, p) && GetKeyState(VK_MENU) >= 0) {
        markClick(p);
        return;
    }
    if (grid) {
        for (int i = 0; i < gridSize && i + pageBase < count(); ++i) {
            auto rect = cellRect(i);
            if (PtInRect(&rect, p)) {
                selection.index = i + pageBase;
                command(Grid);
                break;
            }
        }
    } else if (player.engine && duration() > 0) {
        RECT r = timeline;
        InflateRect(&r, px(8), px(13));
        if (PtInRect(&r, p)) {
            endHover();
            tracking = 1;
            resumeScrub = !trimming && !player.engine->IsPaused() && !player.engine->IsEnded();
            if (resumeScrub) player.engine->Pause();
            DWORD vw{}, vh{};
            scrubDelay = hasVideo && SUCCEEDED(player.engine->GetNativeVideoSize(&vw, &vh)) &&
                                 uint64_t(vw) * vh > 3000000
                             ? 245
                             : 105;
            if (trimming) {
                double scale = (timeline.right - timeline.left) / duration();
                double x = p.x - timeline.left;
                double a = abs(x - range.start * scale), b = abs(x - range.end * scale);
                if (std::min(a, b) < px(14)) tracking = a <= b ? 2 : 3;
                player.engine->Pause();
            }
            SetCapture(window);
            move(p);
        } else if (PtInRect(&body, p))
            command(Play);
    } else if (picture() && PtInRect(&imageRect, p) && PtInRect(&body, p)) {
        if (reading && GetKeyState(VK_MENU) >= 0) {
            readClick(p);
            return;
        }
        if (pickingSubject) {
            auto subject = subjectAt(&p);
            if (subject) {
                resetTile();
                content->bitmap = std::move(subject);
                imageEdited = true;
                content->linear.clear();
                strokes.clear();
                changes.clear();
                pickingSubject = false;
                note = tr(L"Ctrl+C copies  ·  Ctrl+S saves a transparent PNG  ·  Revert restores the photo",
                          L"Ctrl+C copia  ·  Ctrl+S guarda un PNG transparente  ·  Revertir restaura la foto");
            } else
                note = tr(L"Try again farther from the edge", L"Vuelve a intentarlo lejos del borde");
            controls();
            return;
        }
        if (drawing && tool == Tool::text) {
            startText(p);
            return;
        }
        last = p;
        drag = true;
        SetCapture(window);
        if (drawing) {
            if (strokes.size() >= 1024) {
                drag = false;
                ReleaseCapture();
                return;
            }
            float scale = float(canvas().w) / std::max(1L, imageRect.right - imageRect.left);
            bool sign = tool == Tool::signature;
            strokes.push_back({{},
                               sign ? 0xff183770u : ink,
                               std::max(.5f, scale * px(sign                ? 2
                                                        : ink == 0x88ffce24 ? 16
                                                                            : 3)),
                               tool});
            move(p);
        }
    }
}
void ViewWindow::move(POINT p) {
    if (editingMarks && drag && selected()) {
        markMove(p);
        return;
    }
    if (selecting && layerReady) {
        if (firstWord < 0) firstWord = wordAt(selectStart, true);
        int current = wordAt(p, true);
        if (current != lastWord) {
            lastWord = current;
            InvalidateRect(window, &body, FALSE);
        }
        return;
    }
    if (tracking) {
        double t =
            duration() *
            std::clamp(double(p.x - timeline.left) / std::max(1L, timeline.right - timeline.left), 0., 1.);
        if (tracking > 1) {
            range.set(tracking == 2, t, duration());
            scrub(tracking == 2 ? range.start : range.end);
        } else
            scrub(trimming ? std::clamp(t, range.start, range.end) : t);
        RECT bar{0, body.bottom, width(), body.bottom + px(44)};
        InvalidateRect(window, &bar, FALSE);
    } else if (drag && picture()) {
        if (drawing && !strokes.empty()) {
            auto& points = strokes.back().points;
            if (points.size() < 32000) {
                float x = float(p.x - imageRect.left) / std::max(1L, imageRect.right - imageRect.left);
                float y = float(p.y - imageRect.top) / std::max(1L, imageRect.bottom - imageRect.top);
                if (strokes.back().tool != Tool::pen && strokes.back().tool != Tool::signature &&
                    points.size() > 1)
                    points.pop_back();
                auto size = canvas();
                points.emplace_back(std::clamp(x, 0.f, 1.f) * size.w, std::clamp(y, 0.f, 1.f) * size.h);
            }
        } else {
            panX += p.x - last.x;
            panY += p.y - last.y;
        }
        last = p;
        syncHdr();
        InvalidateRect(window, &body, FALSE);
    }
}

void ViewWindow::finishDrag() {
    if (!drag || !drawing || strokes.empty() || !picture()) return;
    auto& points = strokes.back().points;
    if (points.size() < 2) {
        strokes.pop_back();
        return;
    }
    if (strokes.back().tool != Tool::crop) {
        rememberChange(MarkChange::add, int(strokes.size()) - 1);
        return;
    }
    auto a = points.front(), b = points.back();
    strokes.pop_back();
    int x = int(std::min(a.X, b.X)), y = int(std::min(a.Y, b.Y));
    int w = int(std::max(a.X, b.X)) - x, h = int(std::max(a.Y, b.Y)) - y;
    if (w < 2 || h < 2) return;
    auto cropped = cropCanvas(*content->bitmap, {0, x, y, w, h}, canvas());
    if (!cropped) return;
    content->linear.clear();
    content->bitmap = std::move(cropped);
    if (content->directPdf) pdfInk = {unsigned(w), unsigned(h)};
    resetTile();
    imageEdited = true;
    changes.clear();
    if (kind() == Kind::pdf) transforms.push_back({0, x, y, w, h});
    for (auto& stroke : strokes)
        for (auto& p : stroke.points) {
            p.X -= float(x);
            p.Y -= float(y);
        }
    zoom = 1.;
    panX = panY = 0;
    drawing = false;
    if (preferred.fitWidth) alignPage();
    note = format(
        tr(L"Crop %d × %d  ·  Ctrl+S to save a copy", L"Recorte de %d × %d  ·  Ctrl+S guarda una copia"), w, h);
    controls();
}

bool ViewWindow::keyboard(MSG& msg) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    if (msg.message != WM_KEYDOWN) return false;
    auto key = msg.wParam;
    if (caption && msg.hwnd == caption) {
        if (key != VK_ESCAPE && (key != VK_RETURN || GetKeyState(VK_SHIFT) < 0)) return false;
        endText(key == VK_RETURN);
        SetFocus(window);
        return true;
    }
    if (!saving && ctrl && key == 'F') {
        command(FindInFile);
        return true;
    }
    if (findEdit) {
        if (key == VK_ESCAPE) {
            closeFind();
            return true;
        }
        if (key == VK_F3 || (msg.hwnd == findEdit && key == VK_RETURN)) {
            runFind(GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
            return true;
        }
        if (msg.hwnd == findEdit) return false;
    }
    if (savingPdf && key == VK_ESCAPE) {
        cancelPdf = true;
        return true;
    }
    if (key == VK_TAB) {
        std::vector<HWND> enabled;
        for (auto& b : buttons)
            enabled.push_back(b.window);
        if (!enabled.empty()) {
            auto it = std::find(enabled.begin(), enabled.end(), GetFocus());
            int current = it == enabled.end() ? -1 : int(it - enabled.begin());
            SetFocus(enabled[wrap(current, GetKeyState(VK_SHIFT) < 0 ? -1 : 1, int(enabled.size()))]);
        }
        return true;
    }
    if (key == VK_SPACE || key == VK_ESCAPE) {
        if (msg.lParam & (1LL << 30)) return true;
        if (key == VK_ESCAPE && editingMarks)
            command(SelectMark);
        else if (key == VK_ESCAPE && reading)
            command(ReadText);
        else if (key == VK_ESCAPE && pickingSubject)
            command(Subject);
        else if (key == VK_ESCAPE && grid)
            command(Grid);
        else if (key == VK_ESCAPE && full)
            command(Full);
        else
            SendMessageW(window, WM_CLOSE, 0, 0);
        return true;
    }
    if (saving) return true;
    if (IsWindowVisible(officeHost) && (key == VK_UP || key == VK_DOWN || key == VK_NEXT || key == VK_PRIOR)) {
        int step = key == VK_UP || key == VK_PRIOR ? 1 : -1;
        scrollOffice(officeHost, step * WHEEL_DELTA * ((key == VK_PRIOR || key == VK_NEXT) ? 4 : 1));
        return true;
    }
    if (ctrl) {
        switch (key) {
        case VK_RETURN:
            command(Grid);
            return true;
        case 'D':
            if (editingMarks) command(DuplicateMark);
            return true;
        case 'O':
            command(Pick);
            return true;
        case 'S':
            command(Export);
            return true;
        case 'Z':
            command(Undo);
            return true;
        case 'C':
            command(Copy);
            return true;
        case 'A':
            if (reading) {
                if (layerReady) {
                    firstWord = 0;
                    lastWord = int(textLayer->layer.words.size()) - 1;
                    InvalidateRect(window, &body, FALSE);
                } else
                    selectAll = true;
            } else if (IsWindowVisible(edit))
                SendMessageW(edit, EM_SETSEL, 0, -1);
            return true;
        }
    }
    switch (key) {
    case VK_LEFT:
        command(Previous);
        break;
    case VK_RIGHT:
        command(Next);
        break;
    case VK_UP:
    case VK_DOWN: {
        int step = key == VK_UP ? -1 : 1;
        if (preferred.fitWidth && (picture() || flowJump))
            scrollPage(-step * WHEEL_DELTA);
        else if (grid)
            change(step * columns());
        else if (IsWindowVisible(edit))
            SendMessageW(edit, EM_LINESCROLL, 0, step * 3);
        else if (media())
            seek(time() + step * 5);
        else
            filePage(step);
        break;
    }
    case VK_PRIOR:
        command(BackPage);
        break;
    case VK_NEXT:
        command(ForwardPage);
        break;
    case 'A':
        command(SelectMark);
        break;
    case 'C':
        if (editingMarks) command(Style);
        break;
    case VK_DELETE:
        if (editingMarks) command(DeleteMark);
        break;
    case VK_OEM_4:
        if (editingMarks) command(Thinner);
        break;
    case VK_OEM_6:
        if (editingMarks) command(Thicker);
        break;
    case 'B':
        command(PageStrip);
        break;
    case 'W':
        command(FitWidth);
        break;
    case VK_F11:
        command(Full);
        break;
    case VK_F5:
        command(Slides);
        break;
    case VK_OEM_PLUS:
    case VK_ADD:
        command(Larger);
        break;
    case VK_OEM_MINUS:
    case VK_SUBTRACT:
        command(Smaller);
        break;
    case '0':
        command(Fit);
        break;
    case '1':
        command(Actual);
        break;
    case 'S':
        command(Subject);
        break;
    case 'V':
        command(OfficeMode);
        break;
    case 'K':
        command(Play);
        break;
    case 'M':
        command(Mute);
        break;
    case 'X':
    case 'J':
    case 'E':
        if (ctrl) return false;
        command(key == 'X' ? TextTool : key == 'J' ? SignatureTool : EllipseTool);
        break;
    case 'D':
        command(Draw);
        break;
    case 'R':
        command(Rotate);
        break;
    case 'T':
        command(picture() ? ReadText : Trim);
        break;
    case 'L':
        command(Motion);
        break;
    case VK_RETURN:
        if (editingMarks && selected())
            command(EditLabel);
        else if (grid)
            command(Grid);
        else if (int id = GetDlgCtrlID(GetFocus()); id >= Previous && id <= FindInFile)
            command(Command(id));
        else
            command(Open);
        break;
    default:
        return false;
    }
    return true;
}

LRESULT ViewWindow::handle(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_CREATE:
        init();
        return 0;
    case WM_ENTERSIZEMOVE:
        if (!closingView) finishTransition();
        inMove = true;
        return 0;
    case WM_EXITSIZEMOVE:
        inMove = false;
        scheduleTile();
        commitSize();
        return 0;
    case WM_SIZE:
        if (hoverX >= 0) endHover();
        if (w != SIZE_MINIMIZED) {
            observeSize();
            if (picture() && content->previewOnly && !sourceDetail() &&
                LOWORD(l) > content->bitmap->GetWidth() &&
                HIWORD(l) > content->bitmap->GetHeight() + unsigned(px(90)))
                originalPixels();
            if (width() != LOWORD(l) || body.bottom != HIWORD(l) - px(44)) layout();
        }
        return 0;
    case WM_DPICHANGED: {
        bool wasAdjusting = adjusting;
        adjusting = true;
        dpi = HIWORD(w);
        fonts();
        RECT& r = *reinterpret_cast<RECT*>(l);
        SetWindowPos(window, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        observeSize();
        adjusting = wasAdjusting;
        layout();
        return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        if (paperBrush) theme();
        return 0;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {px(520), px(350)};
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        if (holdFrame && !content) ExcludeClipRect(dc, body.left, body.top, body.right, body.bottom);
        paint(dc, ps.rcPaint);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_DRAWITEM:
        drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l));
        return TRUE;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
        if (HWND(l) == edit || HWND(l) == findEdit) {
            SetBkColor(HDC(w), paper);
            SetTextColor(HDC(w), text);
            return LRESULT(paperBrush);
        }
        break;
    case WM_NOTIFY:
        if (reinterpret_cast<NMHDR*>(l)->code == TTN_GETDISPINFOW) {
            auto tip = reinterpret_cast<NMTTDISPINFOW*>(l);
            GetWindowTextW(HWND(tip->hdr.idFrom), tip->szText, ARRAYSIZE(tip->szText));
            return 0;
        }
        break;
    case WM_COMMAND:
        if (findEdit && HWND(l) == findEdit && HIWORD(w) == EN_CHANGE) {
            found = -1;
            findArrival = false;
            findJob.reset();
            findStep = 1;
            SetTimer(window, FindLater, 240, nullptr);
            return 0;
        }
        if (findEdit && HIWORD(w) == BN_CLICKED && LOWORD(w) >= 503 && LOWORD(w) <= 505) {
            if (LOWORD(w) == 505)
                closeFind();
            else {
                SetFocus(findEdit);
                runFind(LOWORD(w) == 503 ? -1 : 1);
            }
            return 0;
        }
        if (caption && HWND(l) == caption && HIWORD(w) == EN_KILLFOCUS) {
            endText(true);
            return 0;
        }
        if (HIWORD(w) == BN_CLICKED && LOWORD(w) >= Previous && LOWORD(w) <= FindInFile) {
            SetFocus(window);
            command(Command(LOWORD(w)));
            return 0;
        }
        break;
    case WM_DROPFILES: {
        auto drop = HDROP(w);
        UINT n = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
        Paths files;
        for (UINT i = 0; i < std::min(n, maxSelection); ++i) {
            wchar_t file[32768];
            if (DragQueryFileW(drop, i, file, ARRAYSIZE(file))) files.emplace_back(file);
        }
        DragFinish(drop);
        if (!saving && !files.empty()) {
            stopSlide();
            detachSource();
            owner = nullptr;
            selection = Selection{};
            selection.files = std::move(files);
            selection.limited = n > maxSelection;
            grid = false;
            refresh();
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(window, &p);
        int delta = GET_WHEEL_DELTA_WPARAM(w);
        if (saving) return 0;
        if (strip && kind() == Kind::pdf && p.x >= pageWidth() && PtInRect(&body, p))
            stripScroll(delta > 0 ? -1 : 1);
        else if (IsWindowVisible(officeHost))
            scrollOffice(officeHost, delta);
        else if (preferred.fitWidth && (picture() || flowJump) && !(w & MK_CONTROL))
            scrollPage(delta);
        else if (grid || (pageCount > 1 && !(w & MK_CONTROL)))
            filePage(delta > 0 ? -1 : 1);
        else if (picture() || (w & MK_CONTROL))
            zoomAt(delta > 0 ? 1.15 : 1. / 1.15, p);
        else if (player.engine)
            player.volumeStep(delta > 0 ? 1 : -1);
        else if (IsWindowVisible(edit))
            SendMessageW(edit, EM_LINESCROLL, 0, delta > 0 ? -3 : 3);
        return 0;
    }
    case WM_LBUTTONDOWN:
        click({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        return 0;
    case WM_MOUSELEAVE:
        endHover();
        return 0;
    case WM_MOUSEMOVE:
        if (player.engine) hover({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        move({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        return 0;
    case WM_LBUTTONUP:
        if (tracking) move({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        if (selecting) readRelease({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        finishDrag();
        [[fallthrough]];
    case WM_CAPTURECHANGED:
        if (tracking) endScrub(true);
        markRelease();
        selecting = false;
        if (GetCapture() == window) ReleaseCapture();
        drag = false;
        tracking = 0;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDBLCLK:
        if (editingMarks)
            command(EditLabel);
        else if (picture() && !reading && !drawing)
            command(zoom == 1. && !preferred.fitWidth ? Actual : Fit);
        return 0;
    case WM_CONTEXTMENU: {
        POINT where{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        menu(l == -1 ? nullptr : &where);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && reading && HWND(w) == window) {
            POINT p{};
            GetCursorPos(&p);
            ScreenToClient(window, &p);
            if (PtInRect(&body, p)) {
                SetCursor(LoadCursorW(nullptr, !layerReady ? IDC_WAIT : linkAt(p) >= 0 ? IDC_HAND : IDC_IBEAM));
                return TRUE;
            }
        }
        if (LOWORD(l) == HTCLIENT && (drawing || pickingSubject)) {
            SetCursor(LoadCursorW(nullptr, IDC_CROSS));
            return TRUE;
        }
        break;
    case WM_TIMER:
        if (w == TransitionEnd) {
            finishTransition();
            return 0;
        }
        if (w == FirstShow) {
            present();
            return 0;
        }
        if (w == HoverFrame) {
            KillTimer(window, HoverFrame);
            hoverQueued = false;
            if (hoverX >= 0) timelineRequest();
            return 0;
        }
        if (w == FindLater) {
            runFind(0);
            return 0;
        }
        if (w == SyncSelection) {
            KillTimer(window, SyncSelection);
            syncSelection();
            return 0;
        }
        if (w == Waiting) {
            KillTimer(window, Waiting);
            holdFrame = false;
            controls();
        }
        if (w == SeekPreview) {
            KillTimer(window, SeekPreview);
            scrubQueued = false;
            if (tracking && player.engine && hasVideo && !player.engine->IsSeeking())
                player.engine->SetCurrentTimeEx(scrubTime, MF_MEDIA_ENGINE_SEEK_MODE_APPROXIMATE);
        }
        if (w == Sharpen) {
            KillTimer(window, Sharpen);
            requestTile();
        }
        if (w == Slideshow && slides && !saving && content) change(1);
        if (w == Animation && animated() && !pausedGif) {
            frame = (frame + 1) % unsigned(content->delays.size());
            content->bitmap->SelectActiveFrame(&Gdiplus::FrameDimensionTime, frame);
            SetTimer(window, Animation, content->delays[frame], nullptr);
            InvalidateRect(window, &body, FALSE);
        }
        if (w == Playback && player.engine) {
            if (trimming && !tracking && time() >= range.end) {
                player.engine->Pause();
                seek(range.start);
            }
            RECT bar{0, body.bottom, width(), body.bottom + px(44)};
            InvalidateRect(window, &bar, FALSE);
        }
        return 0;
    case officeReady:
        if (w == serial && kind() == Kind::office) {
            hasOffice = true;
            if (!preferText && !findEdit)
                command(OfficeMode);
            else
                controls();
            loader.resize();
        }
        return 0;
    case loadedMessage:
        loaded();
        if (opening && content)
            present();
        else if (content && pendingFade) {
            pendingFade = false;
            if (prepareTransition(false, true)) {
                RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
                startTransition(true);
            }
        }
        return 0;
    case playerMessage:
        if (w == serial) playEvent(l);
        return 0;
    case pdfProgress:
        if (savingPdf) {
            note = format(
                tr(L"Saving page %u / %u  ·  Esc to cancel", L"Guardando página %u / %u  ·  Esc cancela"),
                unsigned(w), unsigned(l));
            RECT status{0, body.bottom, width(), body.bottom + px(44)};
            InvalidateRect(window, &status, FALSE);
        }
        return 0;
    case exportMessage:
        saving = false;
        note = savingPdf && cancelPdf && !w ? tr(L"Export cancelled", L"Exportación cancelada")
               : w                          ? tr(L"Copy saved", L"Copia guardada")
                                            : tr(L"Could not save the copy", L"No se pudo guardar la copia");
        if (!w && l == 1 && !cancelPdf)
            note = tr(L"Cannot preserve this PDF. Choose Save flattened PDF in the menu.",
                      L"No se pudo conservar el PDF. En el menú puedes guardar como imágenes.");
        savingPdf = false;
        if (media()) {
            if (l == 2) note = tr(L"Copy saved without re-encoding", L"Copia guardada sin recodificar");
            if (l == 3)
                note = tr(L"Cannot copy the selected format or track losslessly.",
                          L"No se pudo copiar el formato o la pista sin pérdida.");
            if (l == 4)
                note.clear();
            else
                MessageBoxW(window, note.c_str(), L"Light Preview", w ? MB_OK : MB_ICONWARNING);
        }
        controls();
        return 0;
    case WM_DISPLAYCHANGE:
        monitor = nullptr;
        syncHdr();
        break;
    case WM_MOVE:
        if (hoverX >= 0) endHover();
        syncHdr();
        break;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) endHover();
        if (LOWORD(w) != WA_INACTIVE && content && content->autoplay && picture()) command(Motion);
        syncHdr();
        if (LOWORD(w) == WA_INACTIVE && !saving) {
            if (player.engine && pauseOnBlur()) {
                resumeScrub = false;
                if (!player.engine->IsPaused()) player.engine->Pause();
            }
            if (slides) {
                stopSlide();
                controls();
            }
        }
        break;
    case WM_CLOSE:
        if (closingView) {
            finishTransition();
            return 0;
        }
        if (saving) {
            MessageBeep(MB_OK);
            return 0;
        }
        commitSize();
        if (!opening && !transition && GetForegroundWindow() == window && prepareTransition(true)) {
            if (player.engine) player.engine->Pause();
            detachSource();
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
            startTransition();
            if (owner) selection.restoreFocus(owner);
            return 0;
        }
        if (owner && GetForegroundWindow() == window) selection.restoreFocus(owner);
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        if (proxy) DestroyWindow(proxy);
        proxy = nullptr;
        endHover(true);
        detachSource();
        player.close();
        if (owner) {
            if (HWND tray = FindWindowW(L"LightPreview.Tray", nullptr))
                PostMessageW(tray, refreshShortcut, 0, 0);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, msg, w, l);
}

LRESULT CALLBACK ViewWindow::proc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    auto self = reinterpret_cast<ViewWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        self = static_cast<ViewWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        self->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, LONG_PTR(self));
    }
    return self ? self->handle(msg, w, l) : DefWindowProcW(window, msg, w, l);
}

int runViewer(Selection& selection, HWND owner, bool full) {
    ViewWindow viewer(selection);
    viewer.owner = owner;
    viewer.startFull = full;
    POINT p{};
    GetCursorPos(&p);
    MONITORINFO info{sizeof(info)};
    auto monitor = owner ? MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST)
                         : MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(monitor, &info);
    auto& r = info.rcWork;
    viewer.dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    viewer.selectSize();
    auto first = viewer.fileRequest(monitor);
    first.serial = viewer.serial + 1;
    if (!viewer.loader.start(std::move(first))) return 1;
    if (owner && !full && !viewer.preferred.maximized && viewer.motionEnabled()) selection.locate(owner);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&controls);
    auto module = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = module;
    wc.lpszClassName = L"LightPreview.View";
    wc.lpfnWndProc = ViewWindow::proc;
    wc.style = CS_DBLCLKS;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(module, MAKEINTRESOURCEW(1));
    if (!RegisterClassW(&wc)) return 1;
    RECT border{};
    AdjustWindowRectExForDpi(&border, WS_OVERLAPPEDWINDOW, FALSE, 0, viewer.dpi);
    WindowExtent chrome{int(border.right - border.left),
                        int(border.bottom - border.top) + viewer.px(46) + viewer.px(44)};
    auto [w, h] = previewSize({int(r.right - r.left), int(r.bottom - r.top)}, chrome, int(viewer.dpi),
                              classify(viewer.path()), {}, viewer.preferred);
    auto title = Path(basename(viewer.path())) + L"  —  Light Preview";
    auto hwnd = CreateWindowExW(0, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                (r.right + r.left - w) / 2, (r.bottom + r.top - h) / 2, w, h, nullptr, nullptr,
                                module, &viewer);
    if (!hwnd) return 1;
    if (viewer.dpi != (owner ? GetDpiForWindow(owner) : GetDpiForSystem())) viewer.applySize();
    viewer.startFull = false;
    if (full) viewer.setFull(true);
    if (owner) viewer.watchSource();
    // Keep the provisional bounds off screen. The first load presents immediately
    // after sizing and layout. Only slow files need a visible loading state.
    viewer.opening = true;
    if (viewer.content || !SetTimer(hwnd, FirstShow, 180, nullptr)) viewer.present();
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (viewer.transition &&
            (msg.message == WM_KEYDOWN || msg.message == WM_LBUTTONDOWN || msg.message == WM_MOUSEWHEEL)) {
            bool closing = viewer.closingView;
            viewer.finishTransition();
            if (closing) continue;
        }
        if (viewer.keyboard(msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
} // namespace lp
