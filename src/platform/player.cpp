#include "player.h"
#include <wrl/implements.h>
#include <mfidl.h>

namespace lp {
struct Events final
    : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                   IMFMediaEngineNotify> {
    HWND owner{};
    unsigned serial{};
    HRESULT STDMETHODCALLTYPE EventNotify(DWORD type, DWORD_PTR data, DWORD) override {
        if (type == MF_MEDIA_ENGINE_EVENT_NOTIFYSTABLESTATE)
            SetEvent(HANDLE(data));
        else if (type == MF_MEDIA_ENGINE_EVENT_ERROR || type == MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA ||
                 type == MF_MEDIA_ENGINE_EVENT_PLAYING || type == MF_MEDIA_ENGINE_EVENT_PAUSE ||
                 type == MF_MEDIA_ENGINE_EVENT_ENDED || type == MF_MEDIA_ENGINE_EVENT_FORMATCHANGE)
            PostMessageW(owner, playerMessage, serial, type);
        return S_OK;
    }
};

bool Player::open(HWND view, HWND owner, unsigned serial, const Path& path) {
    close();
    if (!started) {
        HMODULE dll = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) return false;
        auto hr = MFStartup(MF_VERSION);
        FreeLibrary(dll);
        if (FAILED(hr)) return false;
        started = true;
    }
    auto events = Microsoft::WRL::Make<Events>();
    if (!events) return false;
    events->owner = owner;
    events->serial = serial;
    ComPtr<IMFAttributes> attributes;
    ComPtr<IMFMediaEngineClassFactory> factory;
    ComPtr<IMFMediaEngine> base;
    if (FAILED(MFCreateAttributes(&attributes, 3)) ||
        FAILED(attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, events.Get())) ||
        FAILED(attributes->SetUINT64(MF_MEDIA_ENGINE_PLAYBACK_HWND, UINT_PTR(view))) ||
        FAILED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateInstance(0, attributes.Get(), &base)) || FAILED(base.As(&engine)))
        return false;
    // Open an existing file stream, never pass a user-provided URL to the engine.
    ComPtr<IMFByteStream> stream;
    if (FAILED(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, path.c_str(),
                            &stream)))
        return false;
    BSTR name = SysAllocString(path.c_str());
    HRESULT hr = engine->SetSourceFromByteStream(stream.Get(), name);
    SysFreeString(name);
    if (FAILED(hr)) return false;
    // Set both before Play so switching files cannot leak a loud first sample.
    if ((muted && FAILED(engine->SetMuted(TRUE))) || (volume != 1. && FAILED(engine->SetVolume(volume))))
        return false;
    return SUCCEEDED(engine->Play());
}

std::vector<AudioTrack> Player::tracks() const {
    std::vector<AudioTrack> result;
    DWORD count{};
    if (!engine || FAILED(engine->GetNumberOfStreams(&count)) || count > 128) return result;
    for (DWORD i = 0; i < count; i++) {
        PROPVARIANT v{};
        bool audio = SUCCEEDED(engine->GetStreamAttribute(i, MF_MT_MAJOR_TYPE, &v)) && v.vt == VT_CLSID &&
                     v.puuid && *v.puuid == MFMediaType_Audio;
        PropVariantClear(&v);
        BOOL active{};
        if (!audio || FAILED(engine->GetStreamSelection(i, &active))) continue;
        auto name = format(tr(L"Track %u", L"Pista %u"), unsigned(result.size() + 1));
        if (SUCCEEDED(engine->GetStreamAttribute(i, MF_SD_LANGUAGE, &v)) && v.vt == VT_LPWSTR && v.pwszVal) {
            View lang(v.pwszVal);
            if (!lang.empty() && lang != L"und" && lang.size() <= 24 &&
                lang.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") ==
                    View::npos)
                name += L"  ·  " + Path(lang);
        }
        PropVariantClear(&v);
        result.push_back({i, active != FALSE, std::move(name)});
    }
    return result;
}
unsigned Player::audioIndex(bool* multiple) const {
    auto audio = tracks();
    if (multiple) *multiple = audio.size() > 1;
    for (unsigned i = 0; i < audio.size(); ++i)
        if (audio[i].active) return i;
    return 0;
}
bool Player::selectTrack(DWORD id) {
    auto audio = tracks();
    if (std::none_of(audio.begin(), audio.end(), [&](const auto& t) { return t.stream == id; })) return false;
    bool ok = true;
    for (auto& t : audio)
        if (t.active != (t.stream == id) && FAILED(engine->SetStreamSelection(t.stream, t.stream == id)))
            ok = false;
    if (ok && SUCCEEDED(engine->ApplyStreamSelections())) return true;
    for (auto& t : audio)
        engine->SetStreamSelection(t.stream, t.active);
    engine->ApplyStreamSelections();
    return false;
}
void Player::volumeStep(int direction) {
    if (!engine) return;
    auto level = std::clamp(volume + direction * .05, 0., 1.);
    if (SUCCEEDED(engine->SetVolume(level))) volume = level;
}

void Player::resize(HWND target, bool fill) {
    if (!engine || !engine->HasVideo()) return;
    RECT area{};
    if (!GetClientRect(target, &area) || area.right <= 0 || area.bottom <= 0) return;
    DWORD w{}, h{}, nw{}, nh{};
    if (FAILED(engine->GetVideoAspectRatio(&w, &h)) || !w || !h) return;
    // Use display aspect ratio even for anamorphic video. Keep small clips
    // at native height until the user explicitly enlarges the window.
    double scale = std::min(double(area.right) / w, double(area.bottom) / h);
    if (!fill && SUCCEEDED(engine->GetNativeVideoSize(&nw, &nh)) && nw && nh) {
        if ((w > h) != (nw > nh)) std::swap(nw, nh);
        scale = std::min(scale, double(nh) / h);
    }
    LONG dx = std::max(1L, std::lround(w * scale)), dy = std::max(1L, std::lround(h * scale));
    LONG x = (area.right - dx) / 2, y = (area.bottom - dy) / 2;
    RECT rect{x, y, x + dx, y + dy};
    if (EqualRect(&last, &rect)) return;
    MFARGB black{0, 0, 0, 255};
    if (SUCCEEDED(engine->UpdateVideoStream(nullptr, &rect, &black))) last = rect;
}
void Player::close() {
    last = {};
    if (engine) {
        engine->Pause();
        engine->Shutdown();
        engine.Reset();
    }
}
Player::~Player() {
    close();
    if (started) MFShutdown();
}
} // namespace lp
