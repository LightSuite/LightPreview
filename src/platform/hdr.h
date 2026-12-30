#pragma once
#include "windows.h"
#include <d2d1_1.h>
#include <dxgi1_6.h>

namespace lp {
bool hdrDisplay(HMONITOR monitor);
class HdrView {
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID2D1DeviceContext> surface;
    ComPtr<ID2D1Bitmap1> photo;
    unsigned width{}, height{};

  public:
    bool init(HWND host, const Content& source);
    bool present(RECT area, RECT destination);
    explicit operator bool() const { return photo != nullptr; }
};
} // namespace lp
