#include "view.h"

namespace lp {
namespace {
constexpr wchar_t settings[] = L"Software\\LightPreview";
const wchar_t* keyName(bool pdf) {
    return pdf ? L"PdfWindow" : L"FileWindow";
}

SavedSize readSize(bool pdf) {
    SavedSize size{};
    DWORD bytes = sizeof(size);
    if (RegGetValueW(HKEY_CURRENT_USER, settings, keyName(pdf), RRF_RT_REG_BINARY, nullptr, &size, &bytes) !=
            ERROR_SUCCESS ||
        bytes != sizeof(size) || !size.valid())
        return {};
    return size;
}
} // namespace

void ViewWindow::commitSize() {
    if (!sizeDirty) return;
    const auto name = keyName(pdfProfile);
    if (preferred.width || preferred.maximized || preferred.fitWidth) {
        RegSetKeyValueW(HKEY_CURRENT_USER, settings, name, REG_BINARY, &preferred, sizeof(preferred));
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, settings, name);
    }
    sizeDirty = false;
}

// Record normal user resizes (including Snap) but not automatic layout, DPI
// changes, minimization or F11. Commit only after a gesture or at close.
void ViewWindow::observeSize() {
    if (full || IsIconic(window)) return;
    RECT rect{};
    if (!GetWindowRect(window, &rect)) return;
    WindowExtent now{int(rect.right - rect.left), int(rect.bottom - rect.top)};
    bool maximized = IsZoomed(window) != FALSE;
    if (sizeReady && !adjusting && IsWindowVisible(window)) {
        if (maximized != bool(preferred.maximized)) {
            preferred.maximized = maximized;
            sizeDirty = true;
        } else if (!maximized && (now.w != lastSize.w || now.h != lastSize.h) && now.w > 0 && now.h > 0) {
            preferred = {now.w, now.h, int(dpi), 0, preferred.fitWidth};
            sizeDirty = true;
        }
    }
    lastSize = now;
}

void ViewWindow::selectSize() {
    bool pdf = !grid && classify(path()) == Kind::pdf;
    if (!sizeReady || pdf != pdfProfile) {
        commitSize();
        pdfProfile = pdf;
        preferred = readSize(pdf);
        if (!pdf) preferred.fitWidth = 0;
        sizeReady = true;
    }
    if (!window) return;
    if (grid || !IsWindowVisible(window) || preferred.width || preferred.maximized ||
        (!pdf && classify(path()) != Kind::image))
        applySize();
}

void ViewWindow::applySize() {
    if (full || IsIconic(window) || inMove || !sizeReady) return;
    if (IsZoomed(window) && preferred.maximized) return;
    adjusting = true;
    if (IsZoomed(window)) ShowWindow(window, SW_RESTORE);
    MONITORINFO screen{sizeof(screen)};
    RECT rect{};
    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &screen) &&
        GetWindowRect(window, &rect)) {
        RECT area = screen.rcWork;
        RECT border{};
        AdjustWindowRectExForDpi(&border, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
        WindowExtent chrome{int(border.right - border.left), int(border.bottom - border.top) + px(46) + px(44)};
        Extent image{};
        if (picture()) image = displayExtent();
        auto type = grid ? Kind::info : (content ? kind() : classify(path()));
        auto size = previewSize({int(area.right - area.left), int(area.bottom - area.top)}, chrome, int(dpi),
                                type, image, preferred);
        int x = std::clamp(rect.left + (rect.right - rect.left - size.w) / 2, area.left, area.right - size.w);
        int y = std::clamp(rect.top + (rect.bottom - rect.top - size.h) / 2, area.top, area.bottom - size.h);
        if (size.w != rect.right - rect.left || size.h != rect.bottom - rect.top || x != rect.left ||
            y != rect.top)
            SetWindowPos(window, nullptr, x, y, size.w, size.h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
        if (preferred.maximized && IsWindowVisible(window)) ShowWindow(window, SW_SHOWMAXIMIZED);
    }
    observeSize();
    adjusting = false;
}

void ViewWindow::setWidthMode(bool enabled) {
    if (!pdfProfile || bool(preferred.fitWidth) == enabled) return;
    preferred.fitWidth = enabled;
    sizeDirty = true;
}

void ViewWindow::automaticSize() {
    if (full) setFull(false);
    preferred = {};
    sizeDirty = true;
    commitSize();
    zoom = 1.;
    panX = panY = 0;
    applySize();
}
} // namespace lp
