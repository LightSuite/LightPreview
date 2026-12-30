#include "attachments.h"
#include <ole2.h>
#include <dwmapi.h>
#include <wrl/implements.h>

namespace lp {
namespace {
constexpr wchar_t className[] = L"LightPreview.Drop";
constexpr UINT hover = WM_APP + 71;
bool useDark() {
    DWORD light = 1, bytes = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
    HIGHCONTRASTW contrast{sizeof(contrast)};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    BOOL dark = !light && !(contrast.dwFlags & HCF_HIGHCONTRASTON);
    return dark != FALSE;
}
struct DropTarget final
    : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDropTarget> {
    HWND panel{};
    Attachments* files{};
    Selection* output{};
    bool supported{}, busy{};
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL, DWORD* effect) override {
        supported = false;
        if (data && !busy && output->files.empty()) {
            UINT formats[] = {CF_HDROP, RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW),
                              RegisterClipboardFormatW(L"PNG"), CF_DIBV5, CF_DIB};
            for (auto id : formats) {
                FORMATETC format{CLIPFORMAT(id), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
                if (id && data->QueryGetData(&format) == S_OK) {
                    supported = true;
                    break;
                }
            }
        }
        if (panel) SendMessageW(panel, hover, supported ? 1 : 2, 0);
        return DragOver(0, {}, effect);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* effect) override {
        *effect = supported ? (*effect & DROPEFFECT_COPY) : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        supported = false;
        if (panel) SendMessageW(panel, hover, 0, 0);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL, DWORD* effect) override {
        DragOver(0, {}, effect);
        if (!*effect || busy || !data) {
            *effect = DROPEFFECT_NONE;
            return DragLeave();
        }
        busy = true;
        supported = false;
        Attachments incoming;
        Selection selection;
        incoming.read(data, selection);
        if (selection.files.empty()) {
            *effect = DROPEFFECT_NONE;
            if (panel) SendMessageW(panel, hover, 2, 0);
        } else {
            files->directory.swap(incoming.directory);
            files->scratch.swap(incoming.scratch);
            *output = std::move(selection);
            if (panel) PostMessageW(panel, WM_CLOSE, 0, 0);
        }
        busy = false;
        return S_OK;
    }
};
LRESULT CALLBACK panelProc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg == hover) {
        SetWindowLongPtrW(window, GWLP_USERDATA, LONG_PTR(w));
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_CLOSE || (msg == WM_KEYDOWN && w == VK_ESCAPE)) {
        ShowWindow(window, SW_HIDE);
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        RECT r{};
        GetClientRect(window, &r);
        auto state = GetWindowLongPtrW(window, GWLP_USERDATA);
        bool active = state == 1;
        if (!active && useDark()) {
            SetDCBrushColor(dc, RGB(31, 33, 39));
            FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            SetTextColor(dc, RGB(241, 243, 249));
        } else {
            FillRect(dc, &r, GetSysColorBrush(active ? COLOR_HIGHLIGHT : COLOR_WINDOW));
            SetTextColor(dc, GetSysColor(active ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
        }
        SetBkMode(dc, TRANSPARENT);
        auto dpi = GetDpiForWindow(window);
        auto font = CreateFontW(-MulDiv(16, dpi, 96), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                CLEARTYPE_QUALITY, 0, L"Segoe UI");
        auto old = SelectObject(dc, font);
        int gap = MulDiv(12, dpi, 96);
        InflateRect(&r, -gap, -gap);
        auto title = active       ? tr(L"Release to preview", L"Suelta para previsualizar")
                     : state == 2 ? tr(L"Try a local file or a copied attachment",
                                       L"Prueba con un archivo local o un adjunto copiado")
                                  : tr(L"Drop a file or image here", L"Suelta aquí un archivo o una imagen");
        DrawTextW(dc, title, -1, &r, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(font);
        auto smallFont = CreateFontW(-MulDiv(13, dpi, 96), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                     CLEARTYPE_QUALITY, 0, L"Segoe UI");
        old = SelectObject(dc, smallFont);
        DrawTextW(dc,
                  tr(L"Mail or chat attachments  ·  Esc to cancel",
                     L"Adjuntos de correo o chat  ·  Esc para cancelar"),
                  -1, &r, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);
        SelectObject(dc, old);
        DeleteObject(smallFont);
        EndPaint(window, &ps);
        return 0;
    }
    return DefWindowProcW(window, msg, w, l);
}
} // namespace
ComPtr<IDropTarget> attachmentTarget(HWND panel, Attachments& files, Selection& selection) {
    auto receiver = Microsoft::WRL::Make<DropTarget>();
    if (!receiver) return {};
    receiver->panel = panel;
    receiver->files = &files;
    receiver->output = &selection;
    return receiver;
}
void receiveDrop(Attachments& files, Selection& selection) {
    if (auto existing = FindWindowW(className, nullptr)) {
        SetForegroundWindow(existing);
        return;
    }
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = panelProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = className;
    if (!RegisterClassW(&wc)) return;
    MONITORINFO screen{sizeof(screen)};
    GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &screen);
    auto r = screen.rcWork;
    HWND panel = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, className, L"Light Preview",
                                 WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, r.right - 395, r.top + 28, 360, 132,
                                 nullptr, nullptr, wc.hInstance, nullptr);
    if (!panel) return;
    BOOL dark = useDark();
    DwmSetWindowAttribute(panel, 20, &dark, sizeof(dark));
    auto target = attachmentTarget(panel, files, selection);
    if (target && SUCCEEDED(RegisterDragDrop(panel, target.Get()))) {
        auto dpi = GetDpiForWindow(panel);
        SetWindowPos(panel, HWND_TOPMOST, r.right - MulDiv(392, dpi, 96), r.top + MulDiv(36, dpi, 96),
                     MulDiv(360, dpi, 96), MulDiv(132, dpi, 96), SWP_SHOWWINDOW);
        SetForegroundWindow(panel);
        MSG msg{};
        while (IsWindowVisible(panel) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        RevokeDragDrop(panel);
    } else
        MessageBoxW(nullptr,
                    tr(L"Windows could not accept drops. Try Ctrl+Alt+Space after copying.",
                       L"Windows no pudo recibir adjuntos. Copia y usa Ctrl+Alt+Espacio."),
                    L"Light Preview", MB_ICONWARNING);
    DestroyWindow(panel);
}
} // namespace lp
