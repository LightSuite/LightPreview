#include "windows.h"
#include <UIAutomation.h>
#include <wrl/implements.h>

namespace lp {
namespace {
constexpr UINT trayEvent = WM_APP + 1, focusEvent = WM_APP + 2;
HWND trayWindow{};
DWORD viewerPid{};
bool paused{}, armed{}, fullArmed{}, copyArmed{}, dropArmed{};
HWINEVENTHOOK foregroundHook{}, focusHook{};
UINT shellRestart{};
NOTIFYICONDATAW icon{};

// XAML can move focus between several controls without any HWND change.
// Subscribe only while this particular island has keyboard focus.
struct HomeEvents final
    : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                   IUIAutomationFocusChangedEventHandler> {
    HWND receiver{};
    HRESULT STDMETHODCALLTYPE HandleFocusChangedEvent(IUIAutomationElement*) override {
        PostMessageW(receiver, focusEvent, 0, 0);
        return S_OK;
    }
};
ComPtr<IUIAutomation> automation;
ComPtr<HomeEvents> events;
void trackHome(bool enabled) {
    if (!enabled && events) {
        automation->RemoveFocusChangedEventHandler(events.Get());
        events.Reset();
        automation.Reset();
    } else if (enabled && !events) {
        auto handler = Microsoft::WRL::Make<HomeEvents>();
        if (!handler) return;
        handler->receiver = trayWindow;
        if (SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&automation))) &&
            SUCCEEDED(automation->AddFocusChangedEventHandler(nullptr, handler.Get())))
            events = handler;
        else
            automation.Reset();
    }
}

void updateHotkeys() {
    trackHome(!paused && homeActive());
    bool enable = !paused && explorerFocus();
    if (enable && !armed) armed = RegisterHotKey(trayWindow, 1, MOD_NOREPEAT, VK_SPACE) != FALSE;
    if (enable && !fullArmed)
        fullArmed = RegisterHotKey(trayWindow, 2, MOD_NOREPEAT | MOD_CONTROL, VK_SPACE) != FALSE;
    if (!enable && armed) {
        UnregisterHotKey(trayWindow, 1);
        armed = false;
    }
    if (!enable && fullArmed) {
        UnregisterHotKey(trayWindow, 2);
        fullArmed = false;
    }
}

void CALLBACK onFocus(HWINEVENTHOOK, DWORD event, HWND, LONG, LONG, DWORD, DWORD) {
    PostMessageW(trayWindow, focusEvent, event, 0);
}

void launch(HWND owner, bool full, bool clipboard = false, bool drop = false) {
    wchar_t exe[32768]{};
    if (!GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe))) return;
    Path args = L"\"" + Path(exe) + L"\" ";
    args += owner       ? format(L"--shell %llu %d", UINT_PTR(owner), int(full))
            : drop      ? L"--drop"
            : clipboard ? L"--clipboard"
                        : L"--pick";
    STARTUPINFOW start{sizeof(start)};
    PROCESS_INFORMATION info{};
    if (owner && viewerPid) {
        // Keep a single Explorer preview. Explicit file launches are independent.
        for (HWND view = FindWindowExW(nullptr, nullptr, L"LightPreview.View", nullptr); view;
             view = FindWindowExW(nullptr, view, L"LightPreview.View", nullptr)) {
            DWORD pid{};
            GetWindowThreadProcessId(view, &pid);
            if (pid == viewerPid) {
                if (GetPropW(view, L"LightPreview.Source") == owner && !full) {
                    PostMessageW(view, WM_CLOSE, 0, 0);
                    return;
                }
                PostMessageW(view, WM_CLOSE, 0, 0);
                break;
            }
        }
    }
    if (CreateProcessW(exe, args.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &info)) {
        if (owner) viewerPid = info.dwProcessId;
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
    }
}

constexpr wchar_t runKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
Path startupCommand() {
    wchar_t exe[32768]{};
    auto n = GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
    if (!n || n >= ARRAYSIZE(exe)) return {};
    return Path(L"\"") + exe + L"\"";
}
bool startsWithWindows() {
    wchar_t value[1024]{};
    DWORD bytes = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, runKey, L"LightPreview", RRF_RT_REG_SZ, nullptr, value, &bytes) ==
               ERROR_SUCCESS &&
           lstrcmpiW(value, startupCommand().c_str()) == 0;
}
bool toggleStartup() {
    if (startsWithWindows())
        return RegDeleteKeyValueW(HKEY_CURRENT_USER, runKey, L"LightPreview") == ERROR_SUCCESS;
    auto command = startupCommand();
    return !command.empty() && command.size() < 260 &&
           RegSetKeyValueW(HKEY_CURRENT_USER, runKey, L"LightPreview", REG_SZ, command.c_str(),
                           DWORD((command.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}
void menu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, tr(L"Preview files…", L"Previsualizar archivos…"));
    AppendMenuW(m, MF_STRING, 7,
                copyArmed
                    ? tr(L"Preview copied attachment\tCtrl+Alt+Space", L"Ver adjunto copiado\tCtrl+Alt+Espacio")
                    : tr(L"Preview copied attachment", L"Ver adjunto copiado"));
    AppendMenuW(m, MF_STRING, 8,
                dropArmed
                    ? tr(L"Drop an attachment…\tCtrl+Shift+Space", L"Recibir adjunto…\tCtrl+Mayús+Espacio")
                    : tr(L"Drop an attachment…", L"Recibir adjunto…"));
    AppendMenuW(m, MF_STRING | (paused ? MF_CHECKED : 0), 2, tr(L"Pause Space", L"Pausar Espacio"));
    AppendMenuW(m, MF_STRING | (startsWithWindows() ? MF_CHECKED : 0), 5,
                tr(L"Start with Windows", L"Iniciar con Windows"));
    AppendMenuW(m, MF_STRING | (pauseOnBlur() ? MF_CHECKED : 0), 6,
                tr(L"Pause media when switching windows", L"Pausar al cambiar de ventana"));
    AppendMenuW(m, MF_STRING, 3, tr(L"Keyboard shortcuts", L"Atajos de teclado"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 4, tr(L"Exit Light Preview", L"Salir de Light Preview"));
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(trayWindow);
    int action = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, trayWindow,
                                nullptr);
    DestroyMenu(m);
    if (action == 8) launch(nullptr, false, false, true);
    if (action == 7) launch(nullptr, false, true);
    if (action == 1) launch(nullptr, false);
    if (action == 2) {
        paused = !paused;
        wcscpy_s(icon.szTip,
                 paused ? tr(L"Light Preview • Paused", L"Light Preview • En pausa") : L"Light Preview");
        Shell_NotifyIconW(NIM_MODIFY, &icon);
        updateHotkeys();
    }
    if ((action == 5 && !toggleStartup()) || (action == 6 && !setPauseOnBlur(!pauseOnBlur())))
        MessageBoxW(trayWindow,
                    tr(L"Windows could not save this preference.", L"Windows no pudo guardar la preferencia."),
                    L"Light Preview", MB_ICONWARNING);
    if (action == 3)
        MessageBoxW(trayWindow,
                    tr(L"Select a file in Explorer, on the desktop or in Open / Save.\n\nSpace   Preview or "
                       L"close\nCtrl + Space "
                       L"  Full screen\n← / →   Browse files\nCtrl + Enter   Index sheet\nF5   Slideshow\nK   "
                       L"Play or pause\n+ / −   Zoom\nF11   Full screen\nS   Select subject\nV   Office or "
                       L"text\nW / 0   Fit PDF width / page\nB   PDF thumbnails\nCtrl + F   Find in file\nD   "
                       L"Draw\nX / J / E   Text, signature, ellipse\nT "
                       L"  Select text or trim media\nA   Edit marks\nCtrl + Shift + Space   Drop "
                       L"attachment\nCtrl + S   Save "
                       L"copy\nEsc   Back or close",
                       L"Selecciona un archivo en el Explorador, escritorio o Abrir / Guardar.\n\nEspacio   "
                       L"Ver o cerrar\nCtrl "
                       L"+ Espacio   Pantalla completa\n← / →   Recorrer archivos\nCtrl + Enter   "
                       L"Miniaturas\nF5   Presentación\nK   Reproducir o pausar\n+ / −   Zoom\nF11   Pantalla "
                       L"completa\nS   Seleccionar sujeto\nV   Office o texto\nW / 0   Ancho / página del "
                       L"PDF\nB   Miniaturas del PDF\nCtrl + F   Buscar en archivo\nD   Dibujar\nX / J / E   "
                       L"Texto, firma, elipse\nA   Editar marcas\nCtrl + Mayús + "
                       L"Espacio   Recibir adjunto\nT   Leer texto o recortar audio "
                       L"o video\nCtrl + S   Guardar copia\nEsc   Volver o cerrar"),
                    L"Light Preview", MB_OK);
    if (action == 4) DestroyWindow(trayWindow);
}

LRESULT CALLBACK trayProc(HWND win, UINT msg, WPARAM key, LPARAM detail) {
    if (msg == shellRestart && shellRestart) {
        Shell_NotifyIconW(NIM_ADD, &icon);
        updateHotkeys();
        return 0;
    }
    switch (msg) {
    case refreshShortcut:
    case focusEvent:
        updateHotkeys();
        // Explorer may restore focus to the list after the foreground event,
        // without a second focus event when a preview closes.
        if (msg == refreshShortcut || key == EVENT_SYSTEM_FOREGROUND) SetTimer(win, 1, 85, nullptr);
        return 0;
    case WM_TIMER:
        KillTimer(win, key);
        updateHotkeys();
        return 0;
    case WM_HOTKEY:
        if (key == 4 && dropArmed) {
            launch(nullptr, false, false, true);
            return 0;
        }
        if (key == 3 && copyArmed) {
            launch(nullptr, false, true);
            return 0;
        }
        if (HWND root = explorerFocus(); root && !paused)
            launch(root, key == 2);
        else
            updateHotkeys();
        return 0;
    case trayEvent:
        if (detail == WM_RBUTTONUP || detail == WM_LBUTTONUP) menu();
        return 0;
    case WM_DESTROY:
        if (dropArmed) UnregisterHotKey(win, 4);
        if (copyArmed) UnregisterHotKey(win, 3);
        paused = true;
        updateHotkeys();
        if (focusHook) UnhookWinEvent(focusHook);
        if (foregroundHook) UnhookWinEvent(foregroundHook);
        Shell_NotifyIconW(NIM_DELETE, &icon);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(win, msg, key, detail);
}
} // namespace
int runTray(HINSTANCE module) {
    HANDLE single = CreateMutexW(nullptr, FALSE, L"Local\\LightPreview.Tray");
    if (!single || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (single) {
            CloseHandle(single);
            launch(nullptr, false);
        }
        return single ? 0 : 1;
    }
    WNDCLASSW wc{};
    wc.hInstance = module;
    wc.lpszClassName = L"LightPreview.Tray";
    wc.lpfnWndProc = trayProc;
    if (!RegisterClassW(&wc)) return 1;
    shellRestart = RegisterWindowMessageW(L"TaskbarCreated");
    trayWindow = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Light Preview", WS_POPUP, 0, 0, 0, 0,
                                 nullptr, nullptr, module, nullptr);
    icon.cbSize = sizeof(icon);
    icon.hWnd = trayWindow;
    icon.uID = 1;
    icon.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    icon.uCallbackMessage = trayEvent;
    icon.hIcon = LoadIconW(module, MAKEINTRESOURCEW(1));
    wcscpy_s(icon.szTip, L"Light Preview");
    foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, onFocus, 0, 0,
                                     WINEVENT_OUTOFCONTEXT);
    focusHook =
        SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, nullptr, onFocus, 0, 0, WINEVENT_OUTOFCONTEXT);
    if (!trayWindow || !foregroundHook || !focusHook || !Shell_NotifyIconW(NIM_ADD, &icon)) {
        MessageBoxW(nullptr,
                    tr(L"Could not start the tray icon or watch Explorer.",
                       L"No se pudo iniciar la bandeja o detectar el Explorador."),
                    L"Light Preview", MB_ICONERROR);
        DestroyWindow(trayWindow);
        return 1;
    }
    dropArmed = RegisterHotKey(trayWindow, 4, MOD_NOREPEAT | MOD_SHIFT | MOD_CONTROL, VK_SPACE) != FALSE;
    copyArmed = RegisterHotKey(trayWindow, 3, MOD_NOREPEAT | MOD_ALT | MOD_CONTROL, VK_SPACE) != FALSE;
    updateHotkeys();
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        DispatchMessageW(&msg);
    CloseHandle(single);
    return 0;
}
} // namespace lp
