#include "view.h"

namespace lp {
namespace {
LRESULT CALLBACK popup(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    if (msg != WM_PAINT && msg != WM_PRINTCLIENT) return DefWindowProcW(h, msg, w, l);
    auto view = reinterpret_cast<ViewWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    PAINTSTRUCT ps{};
    HDC dc = msg == WM_PRINTCLIENT ? HDC(w) : BeginPaint(h, &ps);
    RECT r{};
    GetClientRect(h, &r);
    SetDCBrushColor(dc, view->background);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if (view->hoverImage) {
        int gap = view->px(4);
        Gdiplus::Graphics g(dc);
        r.top = r.bottom - view->px(25);
        g.DrawImage(view->hoverImage.get(), gap, gap, int(r.right) - gap * 2, int(r.top) - gap);
    }
    int seconds = int(std::min(view->hoverTime, 1.e8));
    auto caption = format(L"%d:%02d.%d", seconds / 60, seconds % 60, int(view->hoverTime * 10) % 10);
    auto old = SelectObject(dc, view->bold);
    SetTextColor(dc, view->text);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, caption.c_str(), -1, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    SelectObject(dc, old);
    if (msg == WM_PAINT) EndPaint(h, &ps);
    return 0;
}
} // namespace
void ViewWindow::displayHover() {
    if (hoverX < 0 || !player.engine || IsIconic(window) || GetForegroundWindow() != window) return;
    if (!hoverBox) {
        WNDCLASSW wc{};
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = popup;
        wc.lpszClassName = L"LightPreview.Frame";
        RegisterClassW(&wc);
        hoverBox = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"",
                                   WS_POPUP | WS_BORDER, 0, 0, 0, 0, window, nullptr, wc.hInstance, this);
        if (!hoverBox) return;
    }
    int w = px(hoverImage ? int(hoverImage->GetWidth()) + 10 : 93);
    int h = px(hoverImage ? int(hoverImage->GetHeight()) + 31 : 31);
    POINT p{std::clamp(hoverX - w / 2, 0, std::max(0, width() - w)), body.bottom - h - px(4)};
    ClientToScreen(window, &p);
    SetWindowPos(hoverBox, HWND_TOP, p.x, p.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOCOPYBITS);
    RedrawWindow(hoverBox, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
}
// Coalesce pointer events. Dragging uses the playback decoder only.
// Finish with a normal seek, including clicks shorter than one timer tick.
void ViewWindow::scrub(double seconds) {
    scrubTime = std::clamp(seconds, 0., duration());
    if (hasVideo && !scrubQueued) scrubQueued = SetTimer(window, SeekPreview, scrubDelay, nullptr) != 0;
    hoverTime = scrubTime;
    hoverX = timeline.left + int(scrubTime / std::max(duration(), .001) * (timeline.right - timeline.left));
    displayHover();
}
void ViewWindow::endScrub(bool commit) {
    if (scrubQueued) KillTimer(window, SeekPreview);
    scrubQueued = false;
    if (commit && player.engine && tracking) {
        seek(scrubTime);
        if (resumeScrub) player.engine->Play();
    }
    resumeScrub = false;
    if (tracking) endHover();
    tracking = 0;
    if (!commit && GetCapture() == window && !drag) ReleaseCapture();
}
void ViewWindow::hover(POINT p) {
    if (tracking) return;
    if (!player.engine || live || saving || duration() <= 0 || GetForegroundWindow() != window) return;
    RECT r = timeline;
    InflateRect(&r, px(6), px(15));
    if (!PtInRect(&r, p)) {
        if (hoverX >= 0) endHover();
        return;
    }
    if (hoverX == p.x) return;
    if (hoverX < 0) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
    }
    hoverX = std::clamp(int(p.x), int(timeline.left), int(timeline.right));
    hoverTime = duration() * (hoverX - timeline.left) / std::max(1L, timeline.right - timeline.left);
    displayHover();
    // Coalesce pointer motion. At most one decoder runs on the existing worker.
    if (!hoverQueued && !timelineJob && (hasVideo || !waveTried))
        hoverQueued = SetTimer(window, HoverFrame, 65, nullptr) != 0;
}
void ViewWindow::timelineRequest() {
    if (tracking || !player.engine || live || timelineJob || duration() <= 0 ||
        (hasVideo ? hoverX < 0 : waveTried))
        return;
    timelineJob = std::make_shared<Task>();
    timelineJob->type = hasVideo ? Task::videoFrame : Task::wave;
    timelineJob->seconds = hoverTime;
    timelineJob->duration = duration();
    if (!hasVideo) {
        waveTried = true;
        timelineJob->audioIndex = player.audioIndex();
    }
    Request job{window, serial, path()};
    job.task = timelineJob;
    loader.submit(std::move(job));
}
void ViewWindow::timelineReady() {
    auto job = std::move(timelineJob);
    if (job->type == Task::wave) {
        peaks = std::move(job->peaks);
        RECT r{0, body.bottom, width(), body.bottom + px(44)};
        InvalidateRect(window, &r, FALSE);
    } else if (!tracking && hoverX >= 0) {
        if (std::abs(job->seconds - hoverTime) > .03)
            hoverQueued = SetTimer(window, HoverFrame, 40, nullptr) != 0;
        else {
            hoverImage = std::move(job->image);
            displayHover();
        }
    }
}
void ViewWindow::endHover(bool reset) {
    KillTimer(window, HoverFrame);
    hoverQueued = false;
    if (timelineJob && (reset || timelineJob->type == Task::videoFrame)) {
        timelineJob->cancelled = true;
        timelineJob.reset();
    }
    if (reset) {
        waveTried = false;
        std::vector<BYTE>().swap(peaks);
    }
    if (hoverBox) DestroyWindow(hoverBox);
    hoverBox = nullptr;
    hoverX = -1;
    hoverImage.reset();
}
} // namespace lp
