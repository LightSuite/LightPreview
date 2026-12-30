#pragma once
#include "preview.h"

namespace lp {
// The actual outer dimensions and source DPI preserve exact pixel sizes on
// the same monitor and give a stable logical size across scaling levels.
struct SavedSize {
    int width{}, height{}, dpi{}, maximized{}, fitWidth{};
    bool valid() const {
        if ((maximized != 0 && maximized != 1) || (fitWidth != 0 && fitWidth != 1)) return false;
        if (!width && !height && !dpi) return true;
        return width > 0 && width <= 65536 && height > 0 && height <= 65536 && dpi >= 48 && dpi <= 960;
    }
};
struct WindowExtent {
    int w{}, h{};
};

// Use the same physical pixel limits for the first decode and the automatic window.
inline Extent pdfRoom(WindowExtent work, WindowExtent frame) {
    double w = std::min({work.w * .84, work.h * 1.01, double(std::max(1, work.w - frame.w))});
    double h = std::min(work.h * .80, double(std::max(1, work.h - frame.h)));
    return {std::max(1u, unsigned(std::lround(w))), std::max(1u, unsigned(std::lround(h)))};
}

inline WindowExtent previewSize(WindowExtent work, WindowExtent frame, int dpi, Kind kind, Extent picture,
                                SavedSize saved) {
    auto scaled = [dpi](int n) { return int(std::lround(n * dpi / 96.)); };
    // Reserve native frame, header and footer separately from the page.
    int maxW = std::max(1, work.w), maxH = std::max(1, work.h);
    int w = std::min(scaled(960), int(maxW * .86)), h = std::min(scaled(700), int(maxH * .84));
    if (!saved.valid()) saved = {};
    if (saved.width) {
        w = int(std::lround(double(saved.width) * dpi / saved.dpi));
        h = int(std::lround(double(saved.height) * dpi / saved.dpi));
    } else if (kind == Kind::pdf || (kind == Kind::image && picture.w && picture.h)) {
        // Estimated from the macOS panel. Scale the PDF width ceiling with
        // the work area height so ultrawide screens don't stretch the page.
        if (!picture.w || !picture.h) picture = {595, 842};
        double roomW = std::min(maxW * .84, double(std::max(1, maxW - frame.w)));
        double roomH = std::min(maxH * .80, double(std::max(1, maxH - frame.h)));
        if (kind == Kind::pdf) {
            auto room = pdfRoom({maxW, maxH}, frame);
            roomW = room.w;
            roomH = room.h;
        }
        double size = std::min(roomW / picture.w, roomH / picture.h);
        if (kind == Kind::image) size = std::min(1., size);
        w = frame.w + int(std::lround(saved.fitWidth && kind == Kind::pdf ? roomW : picture.w * size));
        h = frame.h + int(std::lround(picture.h * size));
    }
    return {std::clamp(w, std::min(maxW, scaled(520)), maxW), std::clamp(h, std::min(maxH, scaled(350)), maxH)};
}
} // namespace lp
