#include "platform/windows.h"
#include <commctrl.h>
#include <roapi.h>
#include <ole2.h>
#include "platform/attachments.h"
#pragma comment(                                                                                               \
    linker,                                                                                                    \
    "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

int WINAPI wWinMain(HINSTANCE module, HINSTANCE, PWSTR, int) {
    using namespace lp;
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    spanish = PRIMARYLANGID(GetUserDefaultLangID()) == LANG_SPANISH;
    int argc{};
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;
    if (argc == 1) {
        LocalFree(argv);
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
        int status = runTray(module);
        CoUninitialize();
        return status;
    }
    if (FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 1;
    Gdiplus::GdiplusStartupInput startup;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &startup, nullptr) != Gdiplus::Ok) return 1;
    int status{};
    {
        Attachments attachments;
        Selection selection;
        HWND owner{};
        bool full{};
        if (argc == 4 && View(argv[1]) == L"--shell") {
            owner = HWND(_wcstoui64(argv[2], nullptr, 10));
            full = argv[3][0] == '1';
            if (owner && owner == explorerFocus()) selection.fromExplorer(owner);
        } else if (argc == 2 && View(argv[1]) == L"--drop") {
            if (SUCCEEDED(OleInitialize(nullptr))) {
                receiveDrop(attachments, selection);
                OleUninitialize();
            }
        } else if (argc == 2 && View(argv[1]) == L"--clipboard") {
            if (SUCCEEDED(OleInitialize(nullptr))) {
                ComPtr<IDataObject> data;
                if (SUCCEEDED(OleGetClipboard(&data))) attachments.read(data.Get(), selection);
                data.Reset();
                OleUninitialize();
            }
            if (selection.files.empty())
                MessageBoxW(nullptr,
                            tr(L"Copy a local file, an attachment or a PNG first.",
                               L"Primero copia un archivo local, un adjunto o una imagen PNG."),
                            L"Light Preview", MB_ICONINFORMATION);
        } else if (View(argv[1]) == L"--pick") {
            selection.files = pickFiles(nullptr);
        } else {
            for (int i = 1; i < argc && selection.files.size() < maxSelection; ++i) {
                wchar_t path[32768];
                auto n = GetFullPathNameW(argv[i], ARRAYSIZE(path), path, nullptr);
                if (n && n < ARRAYSIZE(path)) selection.files.emplace_back(path);
            }
        }
        LocalFree(argv);
        if (!selection.files.empty() && (!owner || GetAncestor(GetForegroundWindow(), GA_ROOT) == owner))
            status = runViewer(selection, owner, full);
    }
    Gdiplus::GdiplusShutdown(token);
    RoUninitialize();
    return status;
}
