#include "markup.h"
#include <cstdio>

namespace lp {
namespace {
// Only read the 24-bit PNG produced below by the Windows encoder. Its IDAT
// stream is already a lossless PDF Flate stream with PNG row predictors.
unsigned big32(const BYTE* p) {
    return unsigned(p[0]) << 24 | unsigned(p[1]) << 16 | unsigned(p[2]) << 8 | p[3];
}
bool deflated(Gdiplus::Bitmap& bitmap, std::vector<BYTE>& data) {
    ComPtr<IStream> buffer;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &buffer))) return false;
    constexpr CLSID png{0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e}};
    if (bitmap.Save(buffer.Get(), &png) != Gdiplus::Ok) return false;
    HGLOBAL mem{};
    STATSTG info{};
    if (FAILED(buffer->Stat(&info, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(buffer.Get(), &mem)) ||
        info.cbSize.QuadPart > GlobalSize(mem) || info.cbSize.QuadPart > 64 * 1024 * 1024 ||
        info.cbSize.QuadPart < 33)
        return false;
    size_t size = size_t(info.cbSize.QuadPart);
    data.reserve(size);
    auto p = static_cast<const BYTE*>(GlobalLock(mem));
    if (!p) return false;
    bool end = false;
    if (p[24] == 8 && p[25] == 2 && p[28] == 0) {
        for (size_t pos = 8; pos + 12 <= size;) {
            size_t n = big32(p + pos);
            if (n > size - pos - 12) break;
            if (!memcmp(p + pos + 4, "IDAT", 4)) data.insert(data.end(), p + pos + 8, p + pos + 8 + n);
            if (!memcmp(p + pos + 4, "IEND", 4)) {
                end = true;
                break;
            }
            pos += n + 12;
        }
    }
    GlobalUnlock(mem);
    return end && !data.empty();
}

class PdfOutput {
    HANDLE file;
    unsigned long long offset{};
    std::vector<unsigned long long> offsets{0};
    void put(const void* p, DWORD n) {
        DWORD written{};
        if (offset + n > 9999999999ull || !WriteFile(file, p, n, &written, nullptr) || written != n)
            throw E_FAIL;
        offset += written;
    }
    template <class... Args> void print(const char* fmt, Args... args) {
        char line[512];
        int n = sprintf_s(line, fmt, args...);
        if (n < 0) throw E_FAIL;
        put(line, DWORD(n));
    }
    void object() {
        offsets.push_back(offset);
        print("%zu 0 obj\n", offsets.size() - 1);
    }

  public:
    explicit PdfOutput(HANDLE handle) : file(handle) {}
    void begin(unsigned count) {
        print("%%PDF-1.5\n%%\xE2\xE3\xCF\xD3\n");
        object();
        print("<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
        object();
        print("<< /Type /Pages /Count %u /Kids [", count);
        for (unsigned i = 0; i < count; ++i)
            print("%u 0 R ", 3 + 3 * i);
        print("] >>\nendobj\n");
    }
    void append(Gdiplus::Bitmap& page, float w, float h) {
        unsigned id = unsigned(offsets.size());
        object();
        print("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.4f %.4f] "
              "/Resources << /XObject << /PageImage %u 0 R >> >> /Contents %u 0 R >>\nendobj\n",
              w, h, id + 2, id + 1);
        object();
        char ops[120];
        int length = sprintf_s(ops, "q %.4f 0 0 %.4f 0 0 cm /PageImage Do Q\n", w, h);
        print("<< /Length %d >>\nstream\n%sendstream\nendobj\n", length, ops);
        object();
        std::vector<BYTE> image;
        if (!deflated(page, image)) throw E_FAIL;
        print("<< /Type /XObject /Subtype /Image /Width %u /Height %u /BitsPerComponent 8 "
              "/ColorSpace /DeviceRGB /Filter /FlateDecode /DecodeParms "
              "<< /Predictor 15 /Colors 3 /BitsPerComponent 8 /Columns %u >> /Length %zu >>\nstream\n",
              page.GetWidth(), page.GetHeight(), page.GetWidth(), image.size());
        put(image.data(), DWORD(image.size()));
        print("\nendstream\nendobj\n");
    }
    void finish() {
        auto xref = offset;
        print("xref\n0 %zu\n0000000000 65535 f \n", offsets.size());
        for (size_t i = 1; i < offsets.size(); ++i)
            print("%010llu 00000 n \n", offsets[i]);
        print("trailer\n<< /Size %zu /Root 1 0 R >>\nstartxref\n%llu\n%%%%EOF\n", offsets.size(), xref);
    }
};
} // namespace

bool writePdf(const Path& from, const Path& out, const PageEdits& edits, unsigned expected,
              std::atomic_bool& cancel, HWND window) {
    // CREATE_NEW also protects the original if the file dialog races a rename.
    HANDLE file = CreateFileW(out.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    bool ok = false;
    try {
        PdfSource pdf;
        unsigned n = pdf.open(from);
        if (!n || n != expected || n > 100000) throw E_FAIL;
        PdfOutput writer(file);
        writer.begin(n);
        for (unsigned i = 0; i < n; ++i) {
            if (cancel) throw E_ABORT;
            if (window) PostMessageW(window, pdfProgress, i + 1, n);
            Content content;
            float w{}, h{};
            auto page = pdf.render(i, maxSide, content, w, h);
            if (!page) throw E_FAIL;
            auto edit = edits.find(i);
            if (edit != edits.end() && !transformPage(page, edit->second.transforms, w, h)) throw E_FAIL;
            int pw = page->GetWidth(), ph = page->GetHeight();
            Gdiplus::Bitmap rgb(pw, ph, PixelFormat24bppRGB);
            {
                Gdiplus::Graphics g(&rgb);
                g.Clear(Gdiplus::Color(255, 255, 255));
                if (g.DrawImage(page.get(), 0, 0, pw, ph) != Gdiplus::Ok) throw E_FAIL;
                if (edit != edits.end()) drawStrokes(g, edit->second.strokes);
            }
            page.reset();
            writer.append(rgb, w, h);
        }
        writer.finish();
        ok = !cancel && FlushFileBuffers(file) != FALSE;
    } catch (...) {
    }
    if (!ok) {
        FILE_DISPOSITION_INFO remove{TRUE};
        SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof(remove));
    }
    CloseHandle(file);
    return ok;
}
} // namespace lp
