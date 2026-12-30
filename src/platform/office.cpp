#include "office.h"
#include <propsys.h>

namespace lp {
void OfficePreview::clear() {
    if (handler) handler->Unload();
    handler.Reset();
    host = nullptr;
}

void OfficePreview::resize() {
    RECT rect{};
    if (handler && GetClientRect(host, &rect) && !IsRectEmpty(&rect)) handler->SetRect(&rect);
}

bool OfficePreview::show(HWND parent, const Path& path) {
    auto ext = extension(path);
    auto id = ext == L"docx"   ? L"{84F66100-FF7C-4fb4-B0C0-02CD7FB668FE}"
              : ext == L"xlsx" ? L"{00020827-0000-0000-C000-000000000046}"
              : ext == L"pptx" ? L"{65235197-874B-4A07-BDC5-E65EA825B718}"
                               : nullptr;
    if (!id || !local(path) || !IsWindow(parent)) return false;
    // Leave marked downloads on the passive XML path. Never remove their zone.
    if (GetFileAttributesW((path + L":Zone.Identifier").c_str()) != INVALID_FILE_ATTRIBUTES) return false;
    if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
    CLSID clsid{};
    ComPtr<IPreviewHandler> preview;
    if (FAILED(CLSIDFromString(id, &clsid)) ||
        FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&preview))))
        return false;
    ComPtr<IInitializeWithStream> viaStream;
    ComPtr<IInitializeWithFile> viaFile;
    if (SUCCEEDED(preview.As(&viaStream))) {
        ComPtr<IStream> input;
        if (FAILED(SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr,
                                          &input)) ||
            FAILED(viaStream->Initialize(input.Get(), STGM_READ)))
            return false;
    } else if (FAILED(preview.As(&viaFile)) || FAILED(viaFile->Initialize(path.c_str(), STGM_READ)))
        return false;
    RECT rect{};
    if (!GetClientRect(parent, &rect) || IsRectEmpty(&rect) || FAILED(preview->SetWindow(parent, &rect)) ||
        FAILED(preview->DoPreview())) {
        preview->Unload();
        return false;
    }
    host = parent;
    handler = std::move(preview);
    return true;
}
} // namespace lp
