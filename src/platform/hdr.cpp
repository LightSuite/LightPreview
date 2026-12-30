#include "hdr.h"
#include <d3d11.h>

namespace lp {
bool hdrDisplay(HMONITOR monitor) {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, &adapter))) break;
        for (UINT j = 0;; ++j) {
            ComPtr<IDXGIOutput> base;
            ComPtr<IDXGIOutput6> output;
            DXGI_OUTPUT_DESC1 desc{};
            if (FAILED(adapter->EnumOutputs(j, &base))) break;
            if (SUCCEEDED(base.As(&output)) && SUCCEEDED(output->GetDesc1(&desc)) && desc.Monitor == monitor)
                return desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        }
    }
    return false;
}

bool HdrView::init(HWND host, const Content& source) {
    if (!source.bitmap || source.linear.empty()) return false;
    auto w = source.bitmap->GetWidth(), h = source.bitmap->GetHeight();
    if (size_t(w) * h * 4 != source.linear.size()) return false;
    ComPtr<ID3D11Device> device;
    ComPtr<IDXGIDevice> dx;
    ComPtr<ID2D1Device> draw;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr)) ||
        FAILED(device.As(&dx)) || FAILED(dx->GetAdapter(&adapter)) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))) ||
        FAILED(D2D1CreateDevice(dx.Get(), nullptr, &draw)) ||
        FAILED(draw->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &surface)))
        return false;
    // FP16 flip-model swap chains use linear scRGB with 1.0 representing 80 nits.
    DXGI_SWAP_CHAIN_DESC1 config{};
    config.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    config.SampleDesc.Count = 1;
    config.BufferCount = 2;
    config.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    config.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    config.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    if (FAILED(factory->CreateSwapChainForHwnd(device.Get(), host, &config, nullptr, nullptr, &swap)))
        return false;
    factory->MakeWindowAssociation(GetAncestor(host, GA_ROOT), DXGI_MWA_NO_ALT_ENTER);
    auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                                         D2D1::PixelFormat(config.Format, D2D1_ALPHA_MODE_PREMULTIPLIED));
    return SUCCEEDED(surface->CreateBitmap(D2D1::SizeU(w, h), source.linear.data(), w * 8, &props, &photo));
}

bool HdrView::present(RECT area, RECT destination) {
    unsigned w = area.right - area.left, h = area.bottom - area.top;
    if (!w || !h || !photo) return false;
    if (width != w || height != h) {
        surface->SetTarget(nullptr);
        if (FAILED(swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0))) return false;
        ComPtr<IDXGISurface> buffer;
        ComPtr<ID2D1Bitmap1> target;
        auto targetProps =
            D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                    D2D1::PixelFormat(DXGI_FORMAT_R16G16B16A16_FLOAT, D2D1_ALPHA_MODE_IGNORE));
        if (FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&buffer))) ||
            FAILED(surface->CreateBitmapFromDxgiSurface(buffer.Get(), &targetProps, &target)))
            return false;
        surface->SetTarget(target.Get());
        surface->SetDpi(96, 96);
        width = w;
        height = h;
    }
    surface->BeginDraw();
    surface->Clear(D2D1::ColorF(0u, 1.f));
    auto bounds = D2D1::RectF(float(destination.left - area.left), float(destination.top - area.top),
                              float(destination.right - area.left), float(destination.bottom - area.top));
    surface->DrawBitmap(photo.Get(), &bounds, 1.f, D2D1_INTERPOLATION_MODE_LINEAR, nullptr, nullptr);
    return SUCCEEDED(surface->EndDraw()) && SUCCEEDED(swap->Present(1, 0));
}
} // namespace lp
