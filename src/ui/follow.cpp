#include "view.h"
namespace lp {
namespace {
// One viewer per process. Out-of-context callbacks run on its UI thread.
HWND viewer{}, source{};
HWINEVENTHOOK changed{}, foreground{};
void CALLBACK track(HWINEVENTHOOK, DWORD event, HWND target, LONG, LONG, DWORD, DWORD) {
    if (!viewer || !target || GetAncestor(target, GA_ROOT) != source ||
        GetAncestor(GetForegroundWindow(), GA_ROOT) != source)
        return;
    SetTimer(viewer, SyncSelection, event == EVENT_SYSTEM_FOREGROUND ? 65 : 32, nullptr);
}
} // namespace
void ViewWindow::watchSource() {
    DWORD process{};
    if (!owner || !GetWindowThreadProcessId(owner, &process)) return;
    viewer = window;
    source = owner;
    SetPropW(window, L"LightPreview.Source", owner);
    changed = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_SELECTIONWITHIN, nullptr, track, process, 0,
                              WINEVENT_OUTOFCONTEXT);
    foreground = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, track, process, 0,
                                 WINEVENT_OUTOFCONTEXT);
}
void ViewWindow::detachSource() {
    viewer = source = nullptr;
    if (changed) UnhookWinEvent(changed);
    if (foreground) UnhookWinEvent(foreground);
    changed = foreground = nullptr;
    KillTimer(window, SyncSelection);
    RemovePropW(window, L"LightPreview.Source");
}
void ViewWindow::syncSelection() {
    if (!owner || window != viewer || drag || tracking || saving || trimming || caption || imageEdited ||
        !editedPages.empty() || !strokes.empty() || !transforms.empty() || explorerFocus() != owner)
        return;
    Selection next;
    if (!next.fromExplorer(owner) || next.files.empty() || explorerFocus() != owner) return;
    if (next.files != selection.files || next.index != selection.index) {
        if (!full && !preferred.maximized && motionEnabled()) next.locate(owner);
        selection = std::move(next);
        stopSlide();
        grid = false;
        refresh();
    }
    if (!opening && !IsIconic(window) && !full)
        SetWindowPos(window, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOMOVE | SWP_NOOWNERZORDER);
}
} // namespace lp
