#pragma once
#include "preview.h"

namespace lp {
// Estimate foreground by the cost of crossing edges from the frame vs.
// a seed inside the subject. No model download or full-size graph.
template <class Pixel>
bool isolate(Pixel* pixels, unsigned width, unsigned height, unsigned stride, unsigned seedX, unsigned seedY) {
    if (!pixels || width < 4 || height < 4 || stride < width || uint64_t(width) * height > maxPixels ||
        seedX >= width || seedY >= height)
        return false;
    const unsigned step = std::max(1u, (std::max(width, height) + 639) / 640);
    const int w = int((width + step - 1) / step), h = int((height + step - 1) / step);
    if (w < 4 || h < 4) return false;
    struct Sample {
        int r{}, g{}, b{}, alpha{};
        int foreground = 0x3fffffff, background = 0x3fffffff;
    };
    std::vector<Sample> grid(size_t(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            auto& cell = grid[y * w + x];
            unsigned count = 0;
            for (unsigned v = y * step; v < std::min((y + 1) * step, height); ++v)
                for (unsigned u = x * step; u < std::min((x + 1) * step, width); ++u) {
                    auto color = pixels[size_t(v) * stride + u];
                    cell.r += (color >> 16) & 255;
                    cell.g += (color >> 8) & 255;
                    cell.b += color & 255;
                    cell.alpha += color >> 24;
                    ++count;
                }
            cell.r /= int(count);
            cell.g /= int(count);
            cell.b /= int(count);
            cell.alpha /= int(count);
            if (!x || !y || x == w - 1 || y == h - 1 || cell.alpha < 10) cell.background = 0;
        }
    int seed = int(seedY / step) * w + int(seedX / step);
    if (!grid[seed].background) return false;
    grid[seed].foreground = 0;
    auto relax = [](Sample& a, const Sample& b) {
        int d = std::max({abs(a.r - b.r), abs(a.g - b.g), abs(a.b - b.b), abs(a.alpha - b.alpha)});
        int cost = 1 + std::max(0, d - 3) * std::max(0, d - 3);
        a.background = std::min(a.background, b.background + cost);
        a.foreground = std::min(a.foreground, b.foreground + cost);
    };
    for (int pass = 0; pass < 3; ++pass) {
        for (int i = 0; i < w * h; ++i) {
            if (i % w) relax(grid[i], grid[i - 1]);
            if (i >= w) relax(grid[i], grid[i - w]);
        }
        for (int i = w * h - 1; i >= 0; --i) {
            if (i % w != w - 1) relax(grid[i], grid[i + 1]);
            if (i + w < w * h) relax(grid[i], grid[i + w]);
        }
    }
    if (grid[seed].background < 16 + std::min(w, h) / 2) return false;
    std::vector<int> mask(grid.size());
    unsigned kept = 0;
    for (size_t i = 0; i < grid.size(); ++i) {
        auto& a = grid[i];
        mask[i] = a.background > a.foreground ? 255 : 0;
        if (mask[i]) ++kept;
    }
    if (kept < 3 || kept * 100 > 98 * grid.size()) return false;
    // Interpolate at cell centres. Keep the source resolution and any
    // existing partial transparency in hair, feathering or shadows.
    for (unsigned y = 0; y < height; ++y) {
        float yf = std::max(0.f, (y + .5f) / step - .5f);
        int a = int(yf) * w, b = std::min(a + w, (h - 1) * w);
        float fy = yf - int(yf);
        for (unsigned x = 0; x < width; ++x) {
            auto& pixel = pixels[size_t(y) * stride + x];
            float xf = std::max(0.f, (x + .5f) / step - .5f);
            int l = int(xf), r = std::min(l + 1, w - 1);
            float fx = xf - l;
            float m0 = mask[a + l] + fx * (mask[a + r] - mask[a + l]);
            float m1 = mask[b + l] + fx * (mask[b + r] - mask[b + l]);
            unsigned alpha = (unsigned(m0 + fy * (m1 - m0) + .5f) * (pixel >> 24) + 127) / 255;
            pixel = alpha ? ((pixel & 0xffffffu) | (alpha << 24)) : 0;
        }
    }
    return true;
}
} // namespace lp
