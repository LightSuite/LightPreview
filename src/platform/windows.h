#pragma once
#include "../core/preview.h"
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <objidl.h>
#include <gdiplus.h>
#include <memory>

namespace lp {
using Microsoft::WRL::ComPtr;
using Bitmap = std::unique_ptr<Gdiplus::Bitmap>;
using Paths = std::vector<Path>;
inline bool spanish;
inline bool pauseOnBlur() {
    DWORD value{}, bytes = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\LightPreview", L"PlayInBackground", RRF_RT_REG_DWORD,
                        nullptr, &value, &bytes) != ERROR_SUCCESS ||
           value != 1;
}
inline bool setPauseOnBlur(bool enabled) {
    DWORD value = !enabled;
    return RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\LightPreview", L"PlayInBackground", REG_DWORD, &value,
                           sizeof(value)) == ERROR_SUCCESS;
}
inline const wchar_t* tr(const wchar_t* en, const wchar_t* es) {
    return spanish ? es : en;
}
template <class... Args> Path format(const wchar_t* fmt, Args... args) {
    wchar_t buf[512]{};
    _snwprintf_s(buf, _TRUNCATE, fmt, args...);
    return buf;
}
inline bool available(DWORD attributes) {
    return attributes != INVALID_FILE_ATTRIBUTES &&
           !(attributes & (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_OPEN |
                           FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_DEVICE));
}
inline bool local(const Path& path) {
    return localPath(path) && GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_REMOTE;
}
inline Path displaySize(ULONGLONG bytes) {
    wchar_t buffer[48]{};
    StrFormatByteSizeW(static_cast<LONGLONG>(bytes), buffer, ARRAYSIZE(buffer));
    return buffer;
}

struct Selection {
    Paths files;
    int index = 0;
    bool limited = false, temporary = false;
    ComPtr<IFolderView2> folder;
    // XAML Home does not implement GetFocusedItem. Keep the original
    // selection intact while browsing the view with a private cursor.
    int homeIndex = -1;
    ComPtr<IUnknown> homeFocus;
    RECT anchor{};
    void locate(HWND owner);
    void restoreFocus(HWND owner);
    bool fromExplorer(HWND owner);
    bool adjacent(int step);
};
HWND explorerFocus();
bool homeActive();
int runTray(HINSTANCE module);
int runViewer(Selection& selection, HWND owner, bool fullscreen);
Paths pickFiles(HWND owner);

struct Content {
    Kind kind = Kind::info;
    Path text, detail, note, companion, openLabel;
    Bitmap bitmap;
    std::vector<USHORT> linear; // RGBA half floats, only for extended-range photos.
    unsigned width{}, height{}, pages = 1;
    double pdfScale = 1.; // rendered pixels per Windows logical unit
    std::vector<UINT> delays;
    bool reduced{}, autoplay{}, previewOnly{}, directPdf{};
};
constexpr UINT refreshShortcut = WM_APP + 3, officeReady = WM_APP + 13;
constexpr UINT loadedMessage = WM_APP + 10, playerMessage = WM_APP + 11, exportMessage = WM_APP + 12;
struct Task;
struct Request {
    HWND window;
    unsigned serial;
    Path path;
    unsigned page{};
    bool still{};
    bool thumb{};
    int cell = -1;
    HWND officeHost{};
    Extent viewport{};
    std::shared_ptr<Task> task{};
    bool pdfWidth{};
};
std::unique_ptr<Content> load(const Request& request);
bool readDocument(const Path& path, Content& content);
void decodeGainMap(IStream*, Gdiplus::Bitmap&, Content&);
Bitmap decodeStream(IStream* stream, Content& result, unsigned page, unsigned side, Extent viewport = {},
                    const Task* region = nullptr);
Bitmap mediaCover(const Path& path, bool thumbnail);
Bitmap renderSvg(const Request& request, Content& result, unsigned side);
Extent pdfCanvas(float width, float height, unsigned side, double& scale);
Bitmap renderPdfView(const Request& request, Content& result);
Bitmap renderPdf(const Path& path, unsigned page, unsigned side, Content& result);
bool savePng(Gdiplus::Bitmap& image, const Path& path);
bool predictSubject(Gdiplus::Bitmap& image, unsigned x, unsigned y, bool targeted);
bool selectSubject(Gdiplus::Bitmap& image, unsigned x, unsigned y);
bool copyBitmap(Gdiplus::Bitmap& image, HWND owner);
void share(HWND owner, const Path& path);
bool copyRange(const Path& path, const Path& out, Range range, bool video, unsigned audioIndex = 0);
void trim(HWND window, const Path& path, const Path& out, Range range, bool video, unsigned audioIndex = 0,
          bool multipleAudio = false);
} // namespace lp
