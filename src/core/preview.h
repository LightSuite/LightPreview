#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>

namespace lp {
using Path = std::wstring;
using View = std::wstring_view;
enum class Kind { info, image, pdf, media, text, folder, archive, office, svg, font };
constexpr unsigned maxSelection = 512;
constexpr unsigned maxText = 512 * 1024;
constexpr unsigned maxPixels = 24 * 1024 * 1024;
constexpr unsigned maxSide = 16384;

inline View basename(View path) {
    return path.substr(path.find_last_of(L"\\/") + 1);
}

inline Path extension(View path) {
    const auto name = basename(path);
    const auto pos = name.rfind('.');
    if (pos == View::npos || name.size() - pos > 16) return {};
    Path ext(name.substr(pos + 1));
    for (auto& c : ext)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return ext;
}

inline bool oneOf(View types, View ext) {
    if (ext.empty() || ext.find(' ') != View::npos) return false;
    while (!types.empty()) {
        auto pos = types.find(' ');
        if (types.substr(0, pos) == ext) return true;
        if (pos == View::npos) break;
        types.remove_prefix(pos + 1);
    }
    return false;
}

inline bool videoExtension(View ext) {
    return oneOf(L"mp4 m4v mov avi mkv webm wmv mpeg mpg m2ts 3gp", ext);
}

inline Kind classify(View path) {
    auto ext = extension(path);
    if (oneOf(L"jpg jpeg jpe jfif png apng bmp dib gif tif tiff ico cur webp heic heif avif jxr wdp hdp dng "
              L"arw cr2 cr3 nef orf rw2 raf raw pef srw",
              ext))
        return Kind::image;
    if (videoExtension(ext) || oneOf(L"mp3 flac m4a aac wma wav ogg opus aif aiff alac", ext))
        return Kind::media;
    if (ext == L"pdf") return Kind::pdf;
    if (ext == L"svg") return Kind::svg;
    if (oneOf(L"ttf otf ttc", ext)) return Kind::font;
    if (oneOf(L"docx docm pptx pptm xlsx xlsm odt ods odp epub", ext)) return Kind::office;
    if (oneOf(L"zip jar apk cbz nupkg msix appx msixbundle appxbundle", ext)) return Kind::archive;
    if (oneOf(L"txt md mdx log ini cfg csv tsv json jsonl yaml yml toml xml html htm css js ts tsx jsx py rs c "
              L"cpp h hpp cs java kt sh bat ps1 go rb swift sql srt vtt ass tex lua php dart rtf gitignore env "
              L"diff patch gradle vue config wslconfig editorconfig properties conf rsx psm1 zsh bash",
              ext))
        return Kind::text;
    return Kind::info;
}

inline bool canOpen(View path) {
    // Only deliberate document types. ShellExecute can run scripts and shortcuts.
    auto kind = classify(path);
    if (kind == Kind::pdf || kind == Kind::image || kind == Kind::media || kind == Kind::font ||
        kind == Kind::office || kind == Kind::svg)
        return true;
    return oneOf(L"txt md log csv tsv json xml zip doc xls ppt rtf", extension(path));
}

inline bool localPath(View path) {
    return path.size() >= 3 && ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) &&
           path[1] == ':' && path[2] == '\\' && path.find(':', 2) == View::npos;
}

inline View wslDistribution(View path) {
    if (path.size() < 8 || path.substr(0, 2) != L"\\\\" || path.find_first_of(L":/") != View::npos) return {};
    auto serverEnd = path.find(L'\\', 2);
    if (serverEnd == View::npos || serverEnd > 15) return {};
    Path server(path.substr(2, serverEnd - 2));
    for (auto& c : server)
        if (c >= L'A' && c <= L'Z') c += 32;
    if (server != L"wsl.localhost" && server != L"wsl$") return {};
    auto nameEnd = path.find(L'\\', serverEnd + 1);
    if (nameEnd == View::npos || nameEnd - serverEnd > 256 || path.find(L"\\..\\") != View::npos) return {};
    return path.substr(serverEnd + 1, nameEnd - serverEnd - 1);
}

inline int wrap(int index, int step, int count) {
    if (count < 1) return 0;
    return ((index + step) % count + count) % count;
}

struct Extent {
    unsigned w, h;
};
inline Extent bounded(unsigned w, unsigned h, unsigned side = maxSide) {
    if (!w || !h || !side) return {};
    double scale = std::min({1., double(side) / std::max(w, h), std::sqrt(maxPixels / (double(w) * h))});
    return {std::max(1u, unsigned(w * scale)), std::max(1u, unsigned(h * scale))};
}

struct Range {
    double start{}, end{};
    void set(bool left, double t, double duration) {
        const double gap = std::min(duration, .10);
        if (left)
            start = std::clamp(t, 0., std::max(0., end - gap));
        else
            end = std::clamp(t, std::min(start + gap, duration), duration);
    }
};
} // namespace lp
