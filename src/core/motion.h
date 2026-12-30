#pragma once
#include <string_view>
#include <algorithm>

namespace lp {
// Restrict UUID matching to the respective metadata blocks. A same-stem MOV
// without a matching identifier remains available for manual playback.
inline bool pairedMetadata(std::string_view still, std::string_view movie) {
    using Bytes = std::string_view;
    constexpr Bytes key = "com.apple.quicktime.content.identifier";
    size_t p = still.find("Apple iOS"), m = movie.find(key);
    if (p == Bytes::npos || m == Bytes::npos) return false;
    still = still.substr(p, 65536);
    movie = movie.substr(m + key.size(), 65536);
    auto fold = [](char c) { return c >= 'A' && c <= 'F' ? char(c + 'a' - 'A') : c; };
    auto hex = [&](char c) { return (c >= '0' && c <= '9') || (fold(c) >= 'a' && fold(c) <= 'f'); };
    unsigned candidates = 0;
    for (size_t i = 0; i + 36 <= movie.size() && candidates < 16; ++i) {
        if (movie[i + 8] != '-') continue;
        auto id = movie.substr(i, 36);
        size_t n = 0;
        for (; n < 36; ++n) {
            bool dash = n == 8 || n == 13 || n == 18 || n == 23;
            if (dash ? id[n] != '-' : !hex(id[n])) break;
        }
        if (n != 36) continue;
        ++candidates;
        if (std::search(still.begin(), still.end(), id.begin(), id.end(),
                        [&](char a, char b) { return fold(a) == fold(b); }) != still.end())
            return true;
        i += 35;
    }
    return false;
}
} // namespace lp
