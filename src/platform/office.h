#pragma once
#include "windows.h"

namespace lp {
// COM previewers stay on the reader thread and in the system's separate host.
// The text excerpt remains available if Office isn't installed or refuses the file.
class OfficePreview {
    ComPtr<IPreviewHandler> handler;
    HWND host{};

  public:
    bool show(HWND parent, const Path& path);
    void resize();
    void clear();
    ~OfficePreview() { clear(); }
};
} // namespace lp
