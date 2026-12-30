#include "markup.h"
#include <wincrypt.h>
#include <dpapi.h>

namespace lp {
Gdiplus::RectF boundsOf(const Stroke& stroke) {
    if (stroke.points.empty()) return {};
    auto a = stroke.points[0], b = a;
    for (auto& p : stroke.points) {
        a.X = std::min(a.X, p.X);
        a.Y = std::min(a.Y, p.Y);
        b.X = std::max(b.X, p.X);
        b.Y = std::max(b.Y, p.Y);
    }
    return {a.X, a.Y, b.X - a.X, b.Y - a.Y};
}
bool makeCaption(Stroke& stroke, CaptionStyle style, Gdiplus::PointF origin) {
    using namespace Gdiplus;
    if (style.value.empty() || style.value.size() > 512 || !(style.size > 0)) return false;
    FontFamily family(style.face.c_str());
    GraphicsPath outline(FillModeWinding);
    if (outline.AddString(style.value.c_str(), INT(style.value.size()), &family, style.style, style.size,
                          origin, nullptr) != Ok)
        return false;
    int n = outline.GetPointCount();
    if (n <= 0 || n > 65536) return false;
    Stroke label{{}, stroke.color, 1.f, Tool::text};
    label.points.resize(n);
    label.types.resize(n);
    if (outline.GetPathPoints(label.points.data(), n) != Ok ||
        outline.GetPathTypes(label.types.data(), n) != Ok)
        return false;
    for (int turn = 0; turn < style.turns; ++turn)
        for (auto& p : label.points)
            p = PointF(-p.Y, p.X);
    if (!stroke.points.empty()) {
        auto original = boundsOf(stroke), box = boundsOf(label);
        for (auto& p : label.points) {
            p.X += original.X - box.X;
            p.Y += original.Y - box.Y;
        }
    }
    label.caption = std::make_shared<CaptionStyle>(std::move(style));
    stroke = std::move(label);
    return true;
}
namespace {
constexpr wchar_t key[] = L"Software\\LightPreview", value[] = L"SignatureV1";
constexpr size_t maxPoints = 32000;
struct Vertex {
    float x, y;
    DWORD start;
};
struct ProtectedBytes {
    DATA_BLOB blob{};
    ~ProtectedBytes() {
        if (blob.pbData) {
            SecureZeroMemory(blob.pbData, blob.cbData);
            LocalFree(blob.pbData);
        }
    }
};
} // namespace
bool hasSignature() {
    DWORD n{};
    return RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_BINARY, nullptr, nullptr, &n) ==
               ERROR_SUCCESS &&
           n && n < 512 * 1024;
}
bool forgetSignature() {
    return RegDeleteKeyValueW(HKEY_CURRENT_USER, key, value) == ERROR_SUCCESS;
}
bool rememberSignature(const std::vector<Stroke>& strokes, int selected) {
    if (strokes.empty()) return false;
    size_t last = selected >= 0 ? size_t(selected) : strokes.size() - 1;
    if (last >= strokes.size() || strokes[last].tool != Tool::signature) return false;
    size_t first = last;
    if (selected < 0)
        while (first && strokes[first - 1].tool == Tool::signature)
            --first;
    std::vector<Vertex> vertices;
    for (size_t i = first; i <= last; ++i) {
        auto& part = strokes[i];
        if (part.points.size() + vertices.size() > maxPoints) return false;
        for (size_t j = 0; j < part.points.size(); ++j)
            vertices.push_back(
                {part.points[j].X, part.points[j].Y, DWORD(!j || (j < part.types.size() && part.types[j]))});
    }
    if (vertices.size() < 2) return false;
    DATA_BLOB input{DWORD(vertices.size() * sizeof(Vertex)), reinterpret_cast<BYTE*>(vertices.data())};
    ProtectedBytes encrypted;
    if (!CryptProtectData(&input, L"Light Preview", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                          &encrypted.blob))
        return false;
    return RegSetKeyValueW(HKEY_CURRENT_USER, key, value, REG_BINARY, encrypted.blob.pbData,
                           encrypted.blob.cbData) == ERROR_SUCCESS;
}
bool recallSignature(Stroke& stroke) {
    DWORD n{};
    if (RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_BINARY, nullptr, nullptr, &n) != ERROR_SUCCESS ||
        !n || n > 512 * 1024)
        return false;
    std::vector<BYTE> bytes(n);
    if (RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_BINARY, nullptr, bytes.data(), &n) !=
        ERROR_SUCCESS)
        return false;
    DATA_BLOB input{n, bytes.data()};
    ProtectedBytes raw;
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &raw.blob))
        return false;
    auto count = raw.blob.cbData / sizeof(Vertex);
    if (count < 2 || count > maxPoints || raw.blob.cbData % sizeof(Vertex)) return false;
    Stroke sign{{}, 0xff183770, 2.f, Tool::signature};
    for (size_t i = 0; i < count; ++i) {
        Vertex v{};
        memcpy(&v, raw.blob.pbData + i * sizeof(v), sizeof(v));
        if (!(std::abs(v.x) < 1e6f && std::abs(v.y) < 1e6f)) return false;
        sign.points.emplace_back(v.x, v.y);
        sign.types.push_back(BYTE(v.start != 0));
    }
    stroke = std::move(sign);
    return true;
}
} // namespace lp
