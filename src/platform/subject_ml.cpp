#include "windows.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.AI.MachineLearning.h>

namespace lp {
// Load WinML only on a subject command, never in the tray or during ordinary previews.
bool predictSubject(Gdiplus::Bitmap& image, unsigned x, unsigned y, bool targeted) try {
    using namespace winrt::Windows::AI::MachineLearning;
    wchar_t root[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, root))) return false;
    Path file = Path(root) + L"\\LightPreview\\Models\\u2netp.onnx";
    WIN32_FILE_ATTRIBUTE_DATA attrs{};
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &attrs) ||
        !available(attrs.dwFileAttributes) || (attrs.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        attrs.nFileSizeHigh || attrs.nFileSizeLow != 4574861)
        return false;
    constexpr int side = 320, area = side * side;
    const int w = int(image.GetWidth()), h = int(image.GetHeight());
    if (!w || !h || x >= unsigned(w) || y >= unsigned(h)) return false;
    std::vector<BYTE> pixels(area * 4);
    Gdiplus::Bitmap thumbnail(side, side, side * 4, PixelFormat32bppARGB, pixels.data());
    {
        Gdiplus::Graphics g(&thumbnail);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
        if (g.DrawImage(&image, 0, 0, side, side) != Gdiplus::Ok) return false;
    }
    std::vector<float> input(area * 3);
    for (int i = 0; i < area; ++i) {
        input[i] = (pixels[4 * i + 2] / 255.f - .485f) / .229f;
        input[area + i] = (pixels[4 * i + 1] / 255.f - .456f) / .224f;
        input[area * 2 + i] = (pixels[4 * i] / 255.f - .406f) / .225f;
    }
    auto model = LearningModel::LoadFromFilePath(file);
    LearningModelSession session(model, LearningModelDevice(LearningModelDeviceKind::Cpu));
    LearningModelBinding binding(session);
    auto tensor = TensorFloat::CreateFromArray({1, 3, side, side}, input);
    binding.Bind(model.InputFeatures().GetAt(0).Name(), tensor);
    auto result = session.Evaluate(binding, L"");
    auto output = result.Outputs().Lookup(model.OutputFeatures().GetAt(0).Name()).as<TensorFloat>();
    std::vector<float> mask(area);
    auto values = output.GetAsVectorView();
    if (values.Size() != area || values.GetMany(0, mask) != area) return false;
    auto bounds = std::minmax_element(mask.begin(), mask.end());
    float low = *bounds.first, span = *bounds.second - low;
    if (!(span > .15f) || !std::isfinite(span)) return false;
    for (auto& v : mask)
        v = std::isfinite(v) ? std::clamp(((v - low) / span - .03f) / .94f, 0.f, 1.f) : 0.f;
    if (targeted && mask[(y * side / h) * side + x * side / w] < .45f) return false;
    Gdiplus::BitmapData data{};
    Gdiplus::Rect box(0, 0, w, h);
    if (image.LockBits(&box, Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB,
                       &data) != Gdiplus::Ok)
        return false;
    for (int row = 0; row < h; ++row) {
        auto p = static_cast<BYTE*>(data.Scan0) + row * data.Stride;
        float v = std::clamp((row + .5f) * side / h - .5f, 0.f, float(side - 1));
        auto a = mask.data() + int(v) * side, b = mask.data() + std::min(side - 1, int(v) + 1) * side;
        float fy = v - int(v);
        for (int col = 0; col < w; ++col) {
            float u = std::clamp((col + .5f) * side / w - .5f, 0.f, float(side - 1));
            int l = int(u), r = std::min(side - 1, l + 1);
            float fx = u - l;
            float alpha = (a[l] + (a[r] - a[l]) * fx) * (1 - fy) + (b[l] + (b[r] - b[l]) * fx) * fy;
            p[4 * col + 3] = BYTE(p[4 * col + 3] * std::clamp(alpha, 0.f, 1.f) + .5f);
        }
    }
    image.UnlockBits(&data);
    return true;
} catch (...) {
    return false;
}
} // namespace lp
