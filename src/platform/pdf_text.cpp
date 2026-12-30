#include "reading.h"
#include <cwctype>

namespace lp {
bool webAddress(View address) {
    if (address.empty() || address.size() > 2048) return false;
    auto start = address.substr(0, 8) == L"https://" ? 8u : address.substr(0, 7) == L"http://" ? 7u : 0u;
    if (!start || address.size() <= start || address[start] == L'/' || address[start] == L'.') return false;
    for (wchar_t c : address)
        if (c <= 32 || c == 127 || c == L'\\' || c == L'"' || (c >= 0x202a && c <= 0x202e) ||
            (c >= 0x2066 && c <= 0x2069))
            return false;
    auto host = address.substr(start, address.find_first_of(L"/?#", start) - start);
    return !host.empty() && host.find(L'@') == View::npos;
}

Path Reading::selected(int first, int last) const {
    if (first > last) std::swap(first, last);
    if (first < 0 || last >= int(words.size())) return {};
    Path value;
    for (int i = first; i <= last; ++i) {
        auto& word = words[i];
        if (i != first && word.before) {
            if (word.before == L'\n') value += L'\r';
            value += word.before;
        }
        value += word.value;
    }
    return value;
}

namespace {
// The PDFium C ABI uses opaque handles. Resolve only the read-only APIs used
// below and release the library and document after each job.
using Handle = void*;
struct Access {
    unsigned long length;
    int (*read)(void*, unsigned long, unsigned char*, unsigned long);
    void* context;
};
struct PdfRect {
    float left, top, right, bottom;
};
int readBlock(void* file, unsigned long offset, unsigned char* buffer, unsigned long bytes) {
    LARGE_INTEGER pos{};
    pos.QuadPart = offset;
    DWORD count{};
    return SetFilePointerEx(file, pos, nullptr, FILE_BEGIN) && ReadFile(file, buffer, bytes, &count, nullptr) &&
           bytes == count;
}
struct Engine {
    HMODULE library{};
    HANDLE file = INVALID_HANDLE_VALUE;
    Access access{};
    Handle doc{}, sheet{}, pageText{};
    bool started{};
    template <typename Fn> Fn api(const char* name) {
        auto entry = GetProcAddress(library, name);
        if (!entry) throw E_NOTIMPL;
        Fn fn{};
        static_assert(sizeof(fn) == sizeof(entry));
        memcpy(&fn, &entry, sizeof(fn));
        return fn;
    }
    void (*shutdown)(){};
    void (*closeDoc)(Handle){}, (*closePage)(Handle){}, (*closeText)(Handle){};
    ~Engine() {
        if (pageText) closeText(pageText);
        if (sheet) closePage(sheet);
        if (doc) closeDoc(doc);
        if (started) shutdown();
        if (library) FreeLibrary(library);
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
    bool open(const Path& path, unsigned page) {
        wchar_t root[MAX_PATH]{};
        if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, root))) return false;
        Path dll = Path(root) + L"\\LightPreview\\Pdfium-8216\\pdfium.dll";
        library = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library) return false;
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr);
        LARGE_INTEGER length{};
        if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &length) || length.QuadPart <= 0 ||
            length.QuadPart > MAXDWORD)
            return false;
        access = {length.LowPart, readBlock, file};
        shutdown = api<void (*)()>("FPDF_DestroyLibrary");
        closeDoc = api<void (*)(Handle)>("FPDF_CloseDocument");
        closePage = api<void (*)(Handle)>("FPDF_ClosePage");
        closeText = api<void (*)(Handle)>("FPDFText_ClosePage");
        api<void (*)()>("FPDF_InitLibrary")();
        started = true;
        doc = api<Handle (*)(Access*, const char*)>("FPDF_LoadCustomDocument")(&access, nullptr);
        if (!doc) return false;
        sheet = api<Handle (*)(Handle, int)>("FPDF_LoadPage")(doc, int(page));
        return sheet != nullptr;
    }
};
Path urlFromBytes(const char* bytes, int n) {
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, n, nullptr, 0);
    if (length <= 0) return {};
    Path result(length, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, n, result.data(), length);
    return webAddress(result) ? result : Path{};
}
// The renderer and text reader share PDFium's process-wide lifetime. Only the
// viewer worker touches the library. The tray and native PDF exporter never load it.
struct Pause {
    int version = 1;
    int (*check)(Pause*) = [](Pause*) { return 0; };
    void* user{};
};

Bitmap drawPdf(Engine& engine, unsigned width, unsigned height, int left, int top, int fullW, int fullH) {
    if (!width || !height || uint64_t(width) * height > maxPdfPixels || width > maxSide || height > maxSide ||
        fullW < 1 || fullH < 1)
        return {};
    auto create = engine.api<Handle (*)(int, int, int, void*, int)>("FPDFBitmap_CreateEx");
    auto destroy = engine.api<void (*)(Handle)>("FPDFBitmap_Destroy");
    auto start = engine.api<int (*)(Handle, Handle, int, int, int, int, int, int, Pause*)>(
        "FPDF_RenderPageBitmap_Start");
    auto resume = engine.api<int (*)(Handle, Pause*)>("FPDF_RenderPage_Continue");
    auto close = engine.api<void (*)(Handle)>("FPDF_RenderPage_Close");
    // PDFium writes BGR directly into the GDI+ backing store, including row padding.
    auto image = std::make_unique<Gdiplus::Bitmap>(width, height, PixelFormat24bppRGB);
    Gdiplus::BitmapData data{};
    Gdiplus::Rect region(0, 0, int(width), int(height));
    if (image->LockBits(&region, Gdiplus::ImageLockModeWrite, PixelFormat24bppRGB, &data) != Gdiplus::Ok)
        return {};
    bool ok = false;
    if (data.Stride >= int(width * 3)) {
        constexpr int bgr = 2, annotations = 1, more = 1, done = 2;
        if (Handle surface = create(int(width), int(height), bgr, data.Scan0, data.Stride)) {
            memset(data.Scan0, 255, size_t(data.Stride) * height);
            Pause pause;
            int status = start(surface, engine.sheet, left, top, fullW, fullH, 0, annotations, &pause);
            while (status == more)
                status = resume(engine.sheet, &pause);
            ok = status == done;
            close(engine.sheet);
            destroy(surface);
        }
    }
    if (image->UnlockBits(&data) != Gdiplus::Ok || !ok) return {};
    return image;
}
} // namespace

Bitmap renderPdfView(const Request& request, Content& result) try {
    auto room = request.viewport;
    if (!room.w || !room.h) return {};
    Engine engine;
    if (!engine.open(request.path, request.page)) return {};
    // The basic bitmap API does not draw interactive form widgets.
    if (engine.api<int (*)(Handle)>("FPDF_GetFormType")(engine.doc) != 0) return {};
    int count = engine.api<int (*)(Handle)>("FPDF_GetPageCount")(engine.doc);
    double w = engine.api<float (*)(Handle)>("FPDF_GetPageWidthF")(engine.sheet) * (96. / 72.);
    double h = engine.api<float (*)(Handle)>("FPDF_GetPageHeightF")(engine.sheet) * (96. / 72.);
    if (count < 1 || !(w > 0 && h > 0 && w < 1e6 && h < 1e6)) return {};
    double scale = room.w / w;
    if (!request.pdfWidth) scale = std::min(scale, room.h / h);
    scale = std::min({scale, double(maxSide) / std::max(w, h), std::sqrt(maxPdfPixels / (w * h))});
    unsigned width = std::max(1u, unsigned(std::lround(w * scale)));
    unsigned height = std::max(1u, unsigned(std::lround(h * scale)));
    if (uint64_t(width) * height > maxPdfPixels) height = maxPdfPixels / width;
    auto image = drawPdf(engine, width, height, 0, 0, int(width), int(height));
    if (!image) return {};
    result.pages = unsigned(count);
    auto canvas = pdfCanvas(float(w), float(h), maxSide, result.pdfScale);
    result.width = canvas.w;
    result.height = canvas.h;
    result.pdfScale = width / w;
    result.directPdf = true;
    return image;
} catch (...) {
    return {};
}

Bitmap renderPdfRegion(const Path& path, unsigned page, Box box, unsigned width, unsigned height) try {
    if (!(box.l >= 0 && box.t >= 0 && box.r <= 1 && box.b <= 1 && box.l < box.r && box.t < box.b)) return {};
    double w = width / double(box.r - box.l), h = height / double(box.b - box.t);
    if (!(w >= 1 && h >= 1 && w < 1e7 && h < 1e7)) return {};
    Engine engine;
    if (!engine.open(path, page) || engine.api<int (*)(Handle)>("FPDF_GetFormType")(engine.doc) != 0) return {};
    return drawPdf(engine, width, height, -int(std::lround(w * box.l)), -int(std::lround(h * box.t)),
                   int(std::lround(w)), int(std::lround(h)));
} catch (...) {
    return {};
}

bool readPdfText(const Path& path, unsigned page, Reading& out) try {
    Engine engine;
    if (!engine.open(path, page)) return false;
    auto doc = engine.doc, sheet = engine.sheet;
    auto device =
        engine.api<int (*)(Handle, int, int, int, int, int, double, double, int*, int*)>("FPDF_PageToDevice");
    auto rectangle = [&](double left, double top, double right, double bottom) {
        int x{}, y{}, u{}, v{};
        constexpr int units = 100000;
        if (!device(sheet, 0, 0, units, units, 0, left, top, &x, &y) ||
            !device(sheet, 0, 0, units, units, 0, right, bottom, &u, &v))
            return Box{};
        auto norm = [](int n) { return std::clamp(float(n) / 100000.f, 0.f, 1.f); };
        return Box{norm(std::min(x, u)), norm(std::min(y, v)), norm(std::max(x, u)), norm(std::max(y, v))};
    };
    auto enumerate = engine.api<int (*)(Handle, int*, Handle*)>("FPDFLink_Enumerate");
    auto bounds = engine.api<int (*)(Handle, PdfRect*)>("FPDFLink_GetAnnotRect");
    auto action = engine.api<Handle (*)(Handle)>("FPDFLink_GetAction");
    auto actionType = engine.api<unsigned long (*)(Handle)>("FPDFAction_GetType");
    auto uri = engine.api<unsigned long (*)(Handle, Handle, void*, unsigned long)>("FPDFAction_GetURIPath");
    auto dest = engine.api<Handle (*)(Handle, Handle)>("FPDFLink_GetDest");
    auto goTo = engine.api<Handle (*)(Handle, Handle)>("FPDFAction_GetDest");
    auto pageIndex = engine.api<int (*)(Handle, Handle)>("FPDFDest_GetDestPageIndex");
    int pos = 0;
    Handle annotation{};
    for (int i = 0; i < 1024 && enumerate(sheet, &pos, &annotation); ++i) {
        PdfRect rect{};
        if (!bounds(annotation, &rect)) continue;
        Link link;
        link.box = rectangle(rect.left, rect.top, rect.right, rect.bottom);
        auto target = dest(doc, annotation);
        auto act = action(annotation);
        if (!target && act && actionType(act) == 1) target = goTo(doc, act);
        if (target)
            link.page = pageIndex(doc, target);
        else if (act && actionType(act) == 3) {
            char value[2049]{};
            auto n = uri(doc, act, value, sizeof(value));
            if (n > 1 && n <= sizeof(value) && !value[n - 1]) link.url = urlFromBytes(value, int(n - 1));
        }
        if (link.page >= 0 || !link.url.empty()) out.links.push_back(std::move(link));
    }
    auto text = engine.pageText = engine.api<Handle (*)(Handle)>("FPDFText_LoadPage")(sheet);
    if (!text) return false;
    int count = engine.api<int (*)(Handle)>("FPDFText_CountChars")(text);
    if (count <= 0 || count > 150000) return false;
    auto unicode = engine.api<unsigned (*)(Handle, int)>("FPDFText_GetUnicode");
    auto boundsOf = engine.api<int (*)(Handle, int, double*, double*, double*, double*)>("FPDFText_GetCharBox");
    wchar_t separator{};
    for (int i = 0; i < count; ++i) {
        unsigned c = unicode(text, i);
        if (!c || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) continue;
        if (c <= 32 || c == 160 || c == 0x3000) {
            if (c == 10 || c == 13)
                separator = L'\n';
            else if (!separator)
                separator = L' ';
            continue;
        }
        double l, r, b, t;
        if (!boundsOf(text, i, &l, &r, &b, &t)) continue;
        auto box = rectangle(l, t, r, b);
        if (box.l >= box.r || box.t >= box.b) continue;
        if (!out.words.empty() && !separator) {
            const auto& last = out.words.back();
            if (last.value.size() >= 128 || box.l > last.box.r + .02f || box.r < last.box.l - .02f ||
                box.t > last.box.b || box.b < last.box.t)
                separator = L' ';
        }
        if (out.words.empty() || separator) out.words.push_back({box, {}, separator});
        separator = 0;
        auto& word = out.words.back();
        word.box = {std::min(box.l, word.box.l), std::min(box.t, word.box.t), std::max(box.r, word.box.r),
                    std::max(box.b, word.box.b)};
        if (c <= 0xffff)
            word.value += wchar_t(c);
        else {
            c -= 0x10000;
            word.value += wchar_t(0xd800 + (c >> 10));
            word.value += wchar_t(0xdc00 + (c & 1023));
        }
    }
    return !out.words.empty();
} catch (...) {
    return false;
}

// Return the character offset as well as the word span so repeated hits in
// one word still advance. A line break can match a space in a phrase.
int Reading::find(View query, int from, bool backward, int& first, int& last) const {
    if (query.empty() || words.empty()) return -1;
    Path buffer;
    std::vector<int> offsets;
    offsets.reserve(words.size());
    for (auto& word : words) {
        if (!offsets.empty() && word.before) buffer += L' ';
        offsets.push_back(int(buffer.size()));
        buffer += word.value;
    }
    int start = backward ? 0 : std::max(from, 0);
    int end = backward && from >= 0 ? std::min(from, int(buffer.size())) : int(buffer.size());
    if (end - start < int(query.size())) return -1;
    auto hit = FindStringOrdinal(backward ? FIND_FROMEND : FIND_FROMSTART, buffer.data() + start, end - start,
                                 query.data(), int(query.size()), TRUE);
    if (hit < 0) return -1;
    hit += start;
    first = int(std::upper_bound(offsets.begin(), offsets.end(), hit) - offsets.begin()) - 1;
    last = int(std::lower_bound(offsets.begin(), offsets.end(), hit + int(query.size())) - offsets.begin()) - 1;
    return hit;
}
} // namespace lp
