#pragma once
#include "windows.h"
#include <mfapi.h>
#include <mfmediaengine.h>

namespace lp {
struct AudioTrack {
    DWORD stream;
    bool active;
    Path name;
};
struct Player {
    double volume = 1.;
    RECT last{};
    bool muted{};
    std::vector<AudioTrack> tracks() const;
    unsigned audioIndex(bool* multiple = nullptr) const;
    bool selectTrack(DWORD id);
    void volumeStep(int direction);
    ComPtr<IMFMediaEngineEx> engine;
    bool started{};
    bool open(HWND view, HWND owner, unsigned serial, const Path& path);
    void close();
    void resize(HWND target, bool fill);
    ~Player();
};
} // namespace lp
