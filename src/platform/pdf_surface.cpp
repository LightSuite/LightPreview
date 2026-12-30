#include "markup.h"
#include <d3d11.h>
#include <intrin.h>
#include <tmmintrin.h>
#include <d2d1_1.h>
#include <windows.data.pdf.interop.h>

namespace lp {
// Own the PDF device explicitly. The generic stream renderer can keep a driver
// device alive until DLL teardown, even after closing every page and document.
// WARP also avoids the GPU transfer and image encoder on the readback path.
Bitmap PdfSource::surface(IUnknown* page, UINT width, UINT height, Box rect) {
    ComPtr<ID3D11Device> device;
    ComPtr<IPdfRendererNative> renderer;
    if (!pdfRenderer) {
        auto module = GetModuleHandleW(L"Windows.Data.Pdf.dll");
        if (!module) return {};
        auto address = GetProcAddress(module, "PdfCreateRenderer");
        PFN_PDF_CREATE_RENDERER create{};
        memcpy(&create, &address, sizeof(create));
        ComPtr<IDXGIDevice> dx;
        if (!create ||
            FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                     nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr)) ||
            FAILED(device.As(&dx)) || FAILED(create(dx.Get(), &renderer)))
            return {};
        pdfDevice = device;
        pdfRenderer = renderer;
    } else if (FAILED(pdfDevice.As(&device)) || FAILED(pdfRenderer.As(&renderer)))
        return {};
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> target, readback;
    ComPtr<IDXGISurface> dxSurface;
    auto params = PdfRenderParams({rect.l, rect.t, rect.r, rect.b}, width, height);
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &target)) || FAILED(target.As(&dxSurface)) ||
        FAILED(renderer->RenderPageToSurface(page, dxSurface.Get(), {}, &params)))
        return {};
    desc.BindFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &readback))) return {};
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(&context);
    context->CopyResource(readback.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    // PDF pages are rendered on white. Keep only the color channels for
    // the base page and for the single visible zoom tile.
    static const bool canPack = []() {
        int cpu[4]{};
        __cpuid(cpu, 1);
        return (cpu[2] & (1 << 9)) != 0;
    }();
    bool pack = canPack;
    const int pixelFormat = pack ? PixelFormat24bppRGB : PixelFormat32bppPARGB;
    auto image = std::make_unique<Gdiplus::Bitmap>(width, height, pixelFormat);
    Gdiplus::BitmapData pixels{};
    Gdiplus::Rect box(0, 0, width, height);
    if (image->LockBits(&box, Gdiplus::ImageLockModeWrite, pixelFormat, &pixels) == Gdiplus::Ok) {
        for (UINT y = 0; y < height; ++y) {
            auto dst = static_cast<BYTE*>(pixels.Scan0) + ptrdiff_t(y) * pixels.Stride;
            auto src = static_cast<BYTE*>(mapped.pData) + y * mapped.RowPitch;
            if (!pack) {
                memcpy(dst, src, width * 4);
                continue;
            }
            UINT x = 0;
            auto mask = _mm_setr_epi8(0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, -1, -1, -1, -1);
            for (; x + 6 <= width; x += 4) {
                auto block = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + x * 4));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + x * 3), _mm_shuffle_epi8(block, mask));
            }
            for (; x < width; ++x)
                memcpy(dst + x * 3, src + x * 4, 3);
        }
        image->UnlockBits(&pixels);
    } else
        image.reset();
    context->Unmap(readback.Get(), 0);
    return image;
}
} // namespace lp
