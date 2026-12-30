#include "view.h"
#include <dcomp.h>
#include <dwmapi.h>

namespace lp {
bool ViewWindow::motionEnabled() {
    BOOL enabled{};
    return !GetSystemMetrics(SM_REMOTESESSION) &&
           SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && enabled &&
           SUCCEEDED(DwmIsCompositionEnabled(&enabled)) && enabled;
}
namespace {
// One curve on the compositor per animated property. No frame loop on the UI thread.
bool curve(IDCompositionDesktopDevice* device, float a, float b, float seconds, bool closing,
           ComPtr<IDCompositionAnimation>& animation) {
    float delta = b - a;
    float slope = closing ? 0.f : 3 * delta / seconds;
    float quad = (closing ? delta : -3 * delta) / (seconds * seconds);
    float cubic = closing ? 0.f : delta / (seconds * seconds * seconds);
    return SUCCEEDED(device->CreateAnimation(&animation)) &&
           SUCCEEDED(animation->AddCubic(0, a, slope, quad, cubic)) && SUCCEEDED(animation->End(seconds, b));
}
} // namespace
bool ViewWindow::prepareTransition(bool closing, bool changing) {
    if (!owner || !IsWindow(owner) || !content || full || IsIconic(window) || preferred.maximized || hdrHost ||
        hasOffice || grid || inMove || !motionEnabled() || transition || closingView)
        return false;
    if (changing && (!picture() || animated() || GetForegroundWindow() != window)) return false;
    RECT bounds{};
    if (!GetWindowRect(window, &bounds) || IsRectEmpty(&bounds) ||
        int64_t(bounds.right - bounds.left) * (bounds.bottom - bounds.top) > 4 * 1024 * 1024)
        return false;
    ComPtr<IDCompositionDesktopDevice> device;
    if (FAILED(DCompositionCreateDevice2(nullptr, IID_PPV_ARGS(&device)))) return false;
    auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (style & WS_EX_LAYERED) return false;
    BOOL on = TRUE;
    DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &on, sizeof(on));
    if (FAILED(DwmSetWindowAttribute(window, DWMWA_CLOAK, &on, sizeof(on)))) return false;
    transition = device;
    SetWindowLongPtrW(window, GWL_EXSTYLE, style | WS_EX_LAYERED);
    if (!SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA)) {
        finishTransition();
        return false;
    }
    closingView = closing;
    return true;
}
void ViewWindow::startTransition(bool changing) {
    if (!transition) return;
    auto start = [&]() {
        ComPtr<IDCompositionDesktopDevice> device;
        if (FAILED(transition.As(&device))) return false;
        RECT box{}, area{}, anchor = selection.anchor;
        if (!GetWindowRect(window, &box)) return false;
        area = box;
        bool zooming =
            !changing && !IsRectEmpty(&anchor) &&
            MonitorFromRect(&anchor, MONITOR_DEFAULTTONULL) == MonitorFromRect(&box, MONITOR_DEFAULTTONEAREST);
        if (zooming) UnionRect(&area, &box, &anchor);
        auto dx = box.right - box.left, dy = box.bottom - box.top;
        float initialScale =
            zooming ? std::clamp(float(anchor.bottom - anchor.top) / std::max(1L, dy), .1f, .32f) : 1.f;
        float x = float(box.left - area.left), y = float(box.top - area.top);
        float left = zooming ? (anchor.left + anchor.right - initialScale * dx) / 2 - area.left : x;
        float top = zooming ? (anchor.top + anchor.bottom - initialScale * dy) / 2 - area.top : y;
        UINT ms = changing ? 75u : zooming ? (closingView ? 100u : 140u) : (closingView ? 70u : 90u);
        // A nonactivating, unbuffered proxy displays the redirected window only
        // during the transition. Its source includes the native chrome.
        proxy =
            CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP,
                            L"STATIC", L"", WS_POPUP, area.left, area.top, area.right - area.left,
                            area.bottom - area.top, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        ComPtr<IDCompositionTarget> target;
        ComPtr<IDCompositionVisual2> visual;
        ComPtr<IDCompositionEffectGroup> effect;
        ComPtr<IDCompositionScaleTransform> scale;
        ComPtr<IUnknown> surface;
        if (!proxy || FAILED(device->CreateTargetForHwnd(proxy, TRUE, &target)) ||
            FAILED(device->CreateSurfaceFromHwnd(window, &surface)) || FAILED(device->CreateVisual(&visual)) ||
            FAILED(visual->SetContent(surface.Get())) || FAILED(device->CreateEffectGroup(&effect)))
            return false;
        auto animate = [&](float a, float b, ComPtr<IDCompositionAnimation>& result) {
            if (closingView) std::swap(a, b);
            return curve(device.Get(), a, b, ms / 1000.f, closingView, result);
        };
        ComPtr<IDCompositionAnimation> alpha, s, tx, ty;
        if (!animate(changing ? .78f : 0.f, 1, alpha) || FAILED(effect->SetOpacity(alpha.Get())) ||
            FAILED(visual->SetEffect(effect.Get())))
            return false;
        if (zooming && (!animate(initialScale, 1, s) || !animate(left, x, tx) || !animate(top, y, ty) ||
                        FAILED(device->CreateScaleTransform(&scale)) || FAILED(scale->SetScaleX(s.Get())) ||
                        FAILED(scale->SetScaleY(s.Get())) || FAILED(visual->SetTransform(scale.Get())) ||
                        FAILED(visual->SetOffsetX(tx.Get())) || FAILED(visual->SetOffsetY(ty.Get()))))
            return false;
        if (FAILED(target->SetRoot(visual.Get())) || FAILED(device->Commit())) return false;
        transitionTarget = target;
        if (!SetWindowPos(proxy, HWND_TOP, 0, 0, 0, 0,
                          SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW))
            return false;
        return SetTimer(window, TransitionEnd, ms, nullptr) != 0;
    };
    if (!start()) finishTransition();
}
void ViewWindow::finishTransition() {
    if (!transition) return;
    KillTimer(window, TransitionEnd);
    auto closing = closingView;
    closingView = false;
    transitionTarget.Reset();
    transition.Reset();
    if (!closing) {
        SetWindowLongPtrW(window, GWL_EXSTYLE,
                          GetWindowLongPtrW(window, GWL_EXSTYLE) & ~LONG_PTR(WS_EX_LAYERED));
        BOOL off = FALSE;
        DwmSetWindowAttribute(window, DWMWA_CLOAK, &off, sizeof(off));
        DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &off, sizeof(off));
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
    }
    if (proxy) DestroyWindow(proxy);
    proxy = nullptr;
    if (closing) DestroyWindow(window);
}
} // namespace lp
