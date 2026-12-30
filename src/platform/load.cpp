#include "windows.h"
#include "../core/motion.h"

namespace lp {
// Home includes Linux files as UNC paths. Limit this exception to distributions
// registered for this Windows user. Never attempt to resolve other hosts.
static bool wslLocal(const Path& path) {
    auto name = wslDistribution(path);
    if (name.empty()) return false;
    HKEY key{};
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Lxss", 0, KEY_READ,
                      &key) != ERROR_SUCCESS)
        return false;
    bool found = false;
    for (DWORD i = 0; i < 512; ++i) {
        wchar_t child[100]{}, distro[256]{};
        DWORD n = ARRAYSIZE(child), bytes = sizeof(distro);
        if (RegEnumKeyExW(key, i, child, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        if (RegGetValueW(key, child, L"DistributionName", RRF_RT_REG_SZ, nullptr, distro, &bytes) ==
                ERROR_SUCCESS &&
            CompareStringOrdinal(name.data(), int(name.size()), distro, -1, TRUE) == CSTR_EQUAL) {
            found = true;
            break;
        }
    }
    RegCloseKey(key);
    return found;
}

static void folderListing(const Path& path, Content& result) {
    WIN32_FIND_DATAW data{};
    auto search =
        FindFirstFileExW((path + L"\\*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0);
    unsigned count{};
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if (View(data.cFileName) == L"." || View(data.cFileName) == L"..") continue;
            if (count == 1000) {
                result.text += L"…";
                break;
            }
            ULARGE_INTEGER n{data.nFileSizeLow, data.nFileSizeHigh};
            result.text += (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? Path(tr(L"Folder", L"Carpeta"))
                                                                             : displaySize(n.QuadPart));
            result.text += L"\t\t";
            result.text += data.cFileName;
            result.text += L"\r\n";
            ++count;
        } while (FindNextFileW(search, &data));
        FindClose(search);
    }
    result.detail = format(tr(L"%u%s items", L"%u%s elementos"), count, count == 1000 ? L"+" : L"");
    if (result.text.empty())
        result.text = tr(L"Empty or inaccessible folder.", L"Carpeta vacía o inaccesible.");
}

static std::string metadataBlock(const Path& path, bool tail) {
    constexpr DWORD limit = 512u * 1024;
    std::string bytes(limit, 0);
    HANDLE file =
        CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE | FILE_SHARE_WRITE, nullptr,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    DWORD n{};
    LARGE_INTEGER size{};
    bool read = !tail;
    if (tail && GetFileSizeEx(file, &size) && size.QuadPart > limit) {
        size.QuadPart -= limit;
        read = SetFilePointerEx(file, size, nullptr, FILE_BEGIN) != FALSE;
    }
    if (read) ReadFile(file, bytes.data(), limit, &n, nullptr);
    CloseHandle(file);
    bytes.resize(n);
    return bytes;
}

static bool animation(const Path& path, Content& result) {
    auto gif = std::make_unique<Gdiplus::Bitmap>(path.c_str());
    auto frames = gif->GetFrameCount(&Gdiplus::FrameDimensionTime);
    if (frames < 2 || frames > 2000 || uint64_t(gif->GetWidth()) * gif->GetHeight() > maxPixels) return false;
    UINT n = gif->GetPropertyItemSize(PropertyTagFrameDelay);
    if (!n || n > 65536) return false;
    std::vector<BYTE> bytes(n);
    auto property = reinterpret_cast<Gdiplus::PropertyItem*>(bytes.data());
    if (gif->GetPropertyItem(PropertyTagFrameDelay, n, property) != Gdiplus::Ok ||
        property->length / 4 < frames)
        return false;
    for (UINT i = 0; i < frames; ++i)
        result.delays.push_back(std::clamp(static_cast<UINT*>(property->value)[i], 2u, 6000u) * 10);
    result.width = gif->GetWidth();
    result.height = gif->GetHeight();
    result.bitmap = std::move(gif);
    return true;
}

std::unique_ptr<Content> load(const Request& request) {
    auto content = std::make_unique<Content>();
    auto& result = *content;
    auto& path = request.path;
    try {
        WIN32_FILE_ATTRIBUTE_DATA attributes{};
        if ((!local(path) && !wslLocal(path)) ||
            !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes) ||
            !available(attributes.dwFileAttributes) ||
            (attributes.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT &&
             !(attributes.dwFileAttributes & FILE_ATTRIBUTE_PINNED))) {
            result.note = tr(L"Unavailable. Choose a local, downloaded file.",
                             L"No disponible. Elige un archivo descargado en el equipo.");
            return content;
        }
        if (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (request.task) return content;
            result.kind = Kind::folder;
            if (!request.thumb) folderListing(path, result);
            return content;
        }
        ULARGE_INTEGER size{attributes.nFileSizeLow, attributes.nFileSizeHigh};
        result.detail = displaySize(size.QuadPart);
        auto kind = classify(path);
        result.kind = kind;
        auto ext = extension(path);
        auto side = request.thumb ? 224u : maxSide;
        if (kind == Kind::media && (request.thumb || oneOf(L"mp3 m4a flac ogg aac wma", ext))) {
            try {
                result.bitmap = mediaCover(path, request.thumb);
            } catch (...) {
            }
            return content;
        }
        if (request.thumb && kind == Kind::text) {
            if (readDocument(path, result) && result.text.size() > 360) result.text.resize(360);
            return content;
        }
        if (request.thumb && kind != Kind::image && kind != Kind::pdf && kind != Kind::svg) return content;
        switch (kind) {
        case Kind::image: {
            if (!request.still && !request.thumb && oneOf(L"heic heif jpg jpeg", ext)) {
                auto motion = path.substr(0, path.rfind('.')) + L".mov";
                auto attrs = GetFileAttributesW(motion.c_str());
                if (available(attrs) && !(attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
                    result.companion = motion;
                    auto still = metadataBlock(path, false);
                    if (still.find("Apple iOS") == std::string::npos && oneOf(L"heic heif", ext))
                        still = metadataBlock(path, true);
                    if (still.find("Apple iOS") != std::string::npos)
                        result.autoplay = pairedMetadata(still, metadataBlock(motion, false)) ||
                                          pairedMetadata(still, metadataBlock(motion, true));
                }
            }
            if (size.QuadPart > 512ull * 1024 * 1024) break;
            if (!request.task && !request.thumb && ext == L"gif" && size.QuadPart <= 32 * 1024 * 1024 &&
                animation(path, result))
                break;
            ComPtr<IStream> stream;
            if (SUCCEEDED(SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE,
                                                 nullptr, &stream)))
                result.bitmap = decodeStream(stream.Get(), result, request.page, side, request.viewport,
                                             request.task.get());
            break;
        }
        case Kind::svg:
            if (size.QuadPart <= 8 * 1024 * 1024) result.bitmap = renderSvg(request, result, side);
            break;
        case Kind::pdf:
            if (!request.thumb && request.viewport.w) result.bitmap = renderPdfView(request, result);
            if (!result.bitmap) result.bitmap = renderPdf(path, request.page, side, result);
            break;
        case Kind::font:
            if (size.QuadPart <= 32 * 1024 * 1024) {
                Gdiplus::PrivateFontCollection collection;
                if (collection.AddFontFile(path.c_str()) == Gdiplus::Ok) {
                    Gdiplus::FontFamily family;
                    int found{};
                    collection.GetFamilies(1, &family, &found);
                    if (!found) break;
                    wchar_t name[LF_FACESIZE]{};
                    family.GetFamilyName(name);
                    result.note = name;
                    result.bitmap = std::make_unique<Gdiplus::Bitmap>(1600, 860);
                    Gdiplus::Graphics g(result.bitmap.get());
                    g.Clear(Gdiplus::Color(255, 255, 255));
                    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
                    Gdiplus::SolidBrush ink(Gdiplus::Color(22, 28, 40));
                    int y = 30;
                    for (auto line : {static_cast<const wchar_t*>(name), L"Aa Bb Cc Ññ 0123",
                                      L"ABCDEFGHIJKLMNOPQRSTUVWXYZ", L"abcdefghijklmnopqrstuvwxyz",
                                      L"0123456789    ¿?  ¡!  @ # & %", L"Á É Í Ó Ú   á é í ó ú   ü"}) {
                        int fontSize = y < 300 ? 138 : 76;
                        int style = 0;
                        while (style < 3 && !family.IsStyleAvailable(style))
                            ++style;
                        Gdiplus::Font font(&family, float(fontSize), style, Gdiplus::UnitPixel);
                        g.DrawString(line, -1, &font, Gdiplus::PointF(60.f, float(y)), &ink);
                        y += fontSize + 34;
                    }
                }
            }
            break;
        case Kind::media:
            return content;
        default:
            if (kind == Kind::info && !ext.empty()) {
                FILETIME localTime{};
                SYSTEMTIME modified{};
                wchar_t date[96]{}, clock[96]{};
                if (FileTimeToLocalFileTime(&attributes.ftLastWriteTime, &localTime) &&
                    FileTimeToSystemTime(&localTime, &modified)) {
                    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &modified, nullptr, date, 96,
                                    nullptr);
                    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &modified, nullptr, clock, 96);
                    result.note = format(tr(L"Modified %s  %s", L"Modificado el %s  %s"), date, clock);
                }
                if (oneOf(L"psd doc xls ppt pps ai eps dwg", ext)) {
                    try {
                        result.bitmap = mediaCover(path, false);
                    } catch (...) {
                    }
                    if (result.bitmap) result.note = tr(L"Windows thumbnail", L"Miniatura de Windows");
                }
                return content;
            }
            if (kind == Kind::office && size.QuadPart > 64u * 1024 * 1024) break;
            if (readDocument(path, result)) return content;
        }
        if (result.bitmap) {
            if (!result.width) {
                result.width = result.bitmap->GetWidth();
                result.height = result.bitmap->GetHeight();
            }
            if (kind == Kind::image)
                result.detail = format(L"%u × %u    ·    ", result.width, result.height) + result.detail;
            if (result.reduced && !result.previewOnly)
                result.note = format(tr(L"Preview scaled to %u × %u", L"Vista reducida a %u × %u"),
                                     result.bitmap->GetWidth(), result.bitmap->GetHeight());
            return content;
        }
    } catch (...) {
    }
    result.kind = Kind::info;
    result.note = tr(L"Preview unavailable. Check the file or its codec.",
                     L"Vista no disponible. Comprueba el archivo o su códec.");
    return content;
}
} // namespace lp
