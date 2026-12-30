#include "../platform/markup.h"
#include <roapi.h>
#include "../platform/attachments.h"
#include <wincodec.h>
#include "../platform/hdr.h"
#include "../core/subject.h"
#include "../core/sizing.h"
#include "../core/motion.h"
#include <cstdio>

using namespace lp;
static unsigned checks{}, failures{};
#define CHECK(condition)                                                                                       \
    do {                                                                                                       \
        ++checks;                                                                                              \
        if (!(condition)) {                                                                                    \
            printf("FAIL line %d %s\n", __LINE__, #condition);                                                 \
            ++failures;                                                                                        \
        }                                                                                                      \
    } while (false)

static void attachmentTests() {
    // Exercise OLE virtual files without accessing the user's clipboard.
    ComPtr<IDataObject> data;
    CHECK(SUCCEEDED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data))));
    if (!data) return;
    auto put = [&](const wchar_t* id, LONG index, const void* src, size_t size) {
        STGMEDIUM value{};
        value.tymed = TYMED_HGLOBAL;
        value.hGlobal = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size);
        auto dest = GlobalLock(value.hGlobal);
        if (!dest) return false;
        memcpy(dest, src, size);
        GlobalUnlock(value.hGlobal);
        FORMATETC f{CLIPFORMAT(RegisterClipboardFormatW(id)), nullptr, DVASPECT_CONTENT, index, TYMED_HGLOBAL};
        if (SUCCEEDED(data->SetData(&f, &value, TRUE))) return true;
        ReleaseStgMedium(&value);
        return false;
    };
    FILEGROUPDESCRIPTORW group{};
    group.cItems = 1;
    wcscpy_s(group.fgd[0].cFileName, L"message.txt");
    CHECK(put(CFSTR_FILEDESCRIPTORW, -1, &group, sizeof(group)));
    CHECK(put(CFSTR_FILECONTENTS, 0, "Light Preview", 13));
    Selection selection;
    Path temp;
    {
        Attachments files;
        auto receiver = attachmentTarget(nullptr, files, selection);
        CHECK(receiver != nullptr);
        if (!receiver) return;
        DWORD effect = DROPEFFECT_MOVE;
        CHECK(SUCCEEDED(receiver->DragEnter(data.Get(), 0, {}, &effect)) && !effect);
        CHECK(SUCCEEDED(receiver->DragLeave()) && selection.files.empty());
        effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
        CHECK(SUCCEEDED(receiver->DragEnter(data.Get(), 0, {}, &effect)) && effect == DROPEFFECT_COPY);
        CHECK(SUCCEEDED(receiver->Drop(data.Get(), 0, {}, &effect)) && effect == DROPEFFECT_COPY);
        CHECK(selection.temporary && selection.files.size() == 1);
        if (!selection.files.empty()) {
            temp = selection.files[0];
            CHECK(load({nullptr, 1, temp})->text.find(L"Light Preview") != Path::npos);
        }
    }
    CHECK(!temp.empty() && GetFileAttributesW(temp.c_str()) == INVALID_FILE_ATTRIBUTES);
    wcscpy_s(group.fgd[0].cFileName, L"..\\outside.txt");
    CHECK(put(CFSTR_FILEDESCRIPTORW, -1, &group, sizeof(group)));
    Attachments blocked;
    Selection rejected;
    blocked.read(data.Get(), rejected);
    CHECK(rejected.files.empty());
    data.Reset();
    CHECK(SUCCEEDED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data))));
    if (!data) return;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB};
    STGMEDIUM medium{};
    medium.tymed = TYMED_HGLOBAL;
    medium.hGlobal = GlobalAlloc(GMEM_MOVEABLE, sizeof(info));
    memcpy(GlobalLock(medium.hGlobal), &info, sizeof(info));
    GlobalUnlock(medium.hGlobal);
    FORMATETC dib{CF_DIB, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    CHECK(SUCCEEDED(data->SetData(&dib, &medium, TRUE)));
    Attachments inlineImage;
    Selection image;
    inlineImage.read(data.Get(), image);
    CHECK(image.files.size() == 1 && load({nullptr, 1, image.files.front()})->bitmap);
}
static void markupTests() {
    // Replay an ink-space crop on two different preview resolutions.
    for (int k : {1, 2}) {
        auto bitmap = std::make_unique<Gdiplus::Bitmap>(320 * k, 240 * k, PixelFormat24bppRGB);
        float w = 640, h = 480;
        Extent canvas{640, 480};
        CHECK(transformPage(bitmap, {{1}, {0, 24, 32, 240, 320}}, w, h, &canvas));
        CHECK(canvas.w == 240 && canvas.h == 320 && w == 240 && h == 320);
        CHECK(bitmap->GetWidth() == unsigned(120 * k) && bitmap->GetHeight() == unsigned(160 * k));
        CHECK(!cropCanvas(*bitmap, {0, 230, 310, 20, 20}, canvas));
    }
    Stroke word{{}, 0xff000000, 1, Tool::text};
    CaptionStyle label;
    label.size = 30.f;
    label.value = L"Crédito";
    CHECK(makeCaption(word, label, {37, 57}) && word.caption && !word.points.empty());
    auto pos = boundsOf(word);
    label.value = L"Revised";
    label.turns = 1;
    label.style = 1;
    CHECK(makeCaption(word, label, {0, 0}) && word.caption && word.caption->value == label.value);
    auto newPos = boundsOf(word);
    CHECK(std::abs(pos.X - newPos.X) < .1f && std::abs(pos.Y - newPos.Y) < .1f && newPos.Height > newPos.Width);
    // All writes are redirected to a fresh, volatile test hive, never the user's signature.
    HKEY hive{};
    auto name = format(L"Software\\LightPreview-Test-%lu-%llu", GetCurrentProcessId(), GetTickCount64());
    DWORD mode{};
    bool created = RegCreateKeyExW(HKEY_CURRENT_USER, name.c_str(), 0, nullptr, REG_OPTION_VOLATILE,
                                   KEY_ALL_ACCESS, nullptr, &hive, &mode) == ERROR_SUCCESS &&
                   mode == REG_CREATED_NEW_KEY;
    CHECK(created);
    if (!created) return;
    bool mapped = RegOverridePredefKey(HKEY_CURRENT_USER, hive) == ERROR_SUCCESS;
    CHECK(mapped);
    if (mapped) {
        HKEY store{};
        auto opened = RegCreateKeyExW(hive, L"Software\\LightPreview", 0, nullptr, REG_OPTION_VOLATILE,
                                      KEY_ALL_ACCESS, nullptr, &store, nullptr);
        if (store) RegCloseKey(store);
        CHECK(opened == ERROR_SUCCESS);
        Stroke a{{{2, 4}, {9, 3}}, 0xff000000, 1, Tool::signature};
        Stroke b{{{1, 12}, {9, 8}}, 0xff000000, 1, Tool::signature};
        Stroke restored{};
        CHECK(!hasSignature() && !rememberSignature({word}, 0));
        CHECK(rememberSignature({a, b}, -1) && hasSignature());
        CHECK(recallSignature(restored) && restored.points.size() == 4 && restored.points[3].Y == 8 &&
              restored.types == std::vector<BYTE>({1, 0, 1, 0}));
        CHECK(forgetSignature() && !hasSignature() && !recallSignature(restored));
        CHECK(RegOverridePredefKey(HKEY_CURRENT_USER, nullptr) == ERROR_SUCCESS);
    }
    RegCloseKey(hive);
    RegDeleteTreeW(HKEY_CURRENT_USER, name.c_str());
}
static void subjectTests() {
    std::vector<unsigned> im(80 * 40, 0xff123456);
    CHECK(!isolate(im.data(), 80, 40, 80, 40, 20));
    for (unsigned y = 0; y < 40; ++y)
        for (unsigned x = 0; x < 80; ++x) {
            im[y * 80 + x] = 0xff000000 | (x * 2 << 16) | (y * 3);
            if (x >= 8 && x < 24 && y >= 9 && y < 26) im[y * 80 + x] = 0xff22ff22;
            if (x > 50 && x < 70 && y > 10 && y < 30) im[y * 80 + x] = 0xff2211ff;
        }
    CHECK(isolate(im.data(), 80, 40, 80, 17, 15));
    CHECK(im[15 * 80 + 17] == 0xff22ff22 && im[9 * 80 + 8] == 0xff22ff22);
    CHECK(!im[20 * 80 + 60] && !im[0] && !im[12 * 80 + 7]);
    CHECK(!isolate(im.data(), 80, 40, 80, 81, 15));
}
static void sizingTests() {
    WindowExtent desk{3440, 1392}, frame{16, 129};
    auto portrait = previewSize(desk, frame, 96, Kind::pdf, {595, 842}, {});
    auto wide = previewSize(desk, frame, 96, Kind::pdf, {842, 595}, {});
    auto reading = previewSize(desk, frame, 96, Kind::pdf, {595, 842}, {0, 0, 0, 0, 1});
    CHECK(portrait.h == 1243 && portrait.w == 803);
    CHECK(wide.w > wide.h && wide.w > portrait.w && wide.h < desk.h);
    CHECK(reading.w > portrait.w && reading.h == portrait.h);
    auto compact = previewSize({1366, 728}, frame, 96, Kind::pdf, {595, 842}, {});
    CHECK(compact.w >= 520 && compact.h > 680 && compact.h <= 728);
    auto large = previewSize(desk, frame, 96, Kind::image, {4000, 3000}, {});
    CHECK(large.h == 1243 && large.w == 1501);
    auto tiny = previewSize(desk, frame, 96, Kind::image, {320, 200}, {});
    CHECK(tiny.w == 520 && tiny.h == 350);
    SavedSize manual{1101, 815, 96, 0, 1};
    auto exact = previewSize(desk, frame, 96, Kind::pdf, {595, 842}, manual);
    CHECK(exact.w == 1101 && exact.h == 815);
    auto scaled = previewSize(desk, frame, 144, Kind::image, {100, 100}, manual);
    CHECK(scaled.w == 1652 && scaled.h == 1223);
    auto limited = previewSize({1000, 740}, frame, 144, Kind::pdf, {600, 400}, manual);
    CHECK(limited.w == 1000 && limited.h == 740);
    auto corrupt = previewSize(desk, frame, 96, Kind::text, {}, {-7, 999, 0, 0});
    CHECK(corrupt.w == 960 && corrupt.h == 700);
    auto empty = previewSize(desk, frame, 96, Kind::pdf, {}, {});
    CHECK(empty.w == portrait.w && empty.h == portrait.h);
    for (auto shape : {Extent{1, 100000}, Extent{999999, 2}, Extent{0, 1}}) {
        auto sz = previewSize({400, 320}, frame, 192, Kind::pdf, shape, {});
        CHECK(sz.w == 400 && sz.h == 320);
    }
}
static void core() {
    sizingTests();
    subjectTests();
    const char* still = "Apple iOS abcdef01-2222-3333-4444-555555555555";
    CHECK(pairedMetadata(still, "com.apple.quicktime.content.identifier abcdef01-2222-3333-4444-555555555555"));
    CHECK(
        !pairedMetadata(still, "com.apple.quicktime.content.identifier abcdef02-2222-3333-4444-555555555555"));
    CHECK(!pairedMetadata(still, "abcdef01-2222-3333-4444-555555555555"));
    CHECK(!pairedMetadata("", ""));
    CHECK(pairedMetadata(still, "com.apple.quicktime.content.identifier ffffffff-2222-3333-4444-555555555555 "
                                "ABCDEF01-2222-3333-4444-555555555555"));
    CHECK(basename(L"C:\\a.b\\p.jpg") == L"p.jpg");
    CHECK(basename(L"simple") == L"simple");
    CHECK(extension(L"C:\\a.b\\p") == L"");
    CHECK(extension(L"á.PnG") == L"png");
    CHECK(classify(L"music.M4A") == Kind::media);
    CHECK(classify(L"film.Mp4") == Kind::media);
    CHECK(classify(L"code.ts") == Kind::text);
    CHECK(classify(L"photo.heic") == Kind::image);
    CHECK(classify(L"a.svg") == Kind::svg);
    CHECK(classify(L"pages.PDF") == Kind::pdf);
    CHECK(classify(L"work.xlsx") == Kind::office);
    CHECK(classify(L"a.ZIP") == Kind::archive);
    CHECK(classify(L"app.MSIX") == Kind::archive);
    CHECK(classify(L"app.appxbundle") == Kind::archive);
    CHECK(!canOpen(L"app.msix"));
    CHECK(classify(L"font.TTF") == Kind::font);
    CHECK(classify(L"p.jpg.exe") == Kind::info);
    CHECK(classify(L"file.mp") == Kind::info);
    CHECK(!canOpen(L"sample.js"));
    CHECK(!canOpen(L"sample.cmd"));
    CHECK(!canOpen(L"sample.lnk"));
    CHECK(canOpen(L"photo.jpg"));
    CHECK(localPath(L"C:\\photos\\photo.jpg"));
    CHECK(!localPath(L"C:\\file:extra"));
    CHECK(!localPath(L"\\\\server\\share"));
    CHECK(!localPath(L"https://example.test/"));
    CHECK(wslDistribution(L"\\\\wsl.localhost\\Ubuntu-24.04\\home\\sample.md") == L"Ubuntu-24.04");
    CHECK(wslDistribution(L"\\\\WSL$\\Ubuntu\\etc\\hosts") == L"Ubuntu");
    CHECK(wslDistribution(L"\\\\wsl.localhost.example.test\\Ubuntu\\home\\notes.md").empty());
    CHECK(wslDistribution(L"\\\\wsl$\\..\\data").empty());
    CHECK(wslDistribution(L"\\\\server\\Ubuntu\\etc").empty());
    CHECK(classify(L".wslconfig") == Kind::text);
    CHECK(!available(FILE_ATTRIBUTE_OFFLINE));
    CHECK(!available(FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS));
    CHECK(!available(INVALID_FILE_ATTRIBUTES));
    CHECK(wrap(0, -1, 3) == 2 && wrap(2, 1, 3) == 0);
    CHECK(wrap(1, -4, 2) == 1 && wrap(0, 1, 0) == 0);
    CHECK(bounded(640, 480).w == 640);
    CHECK(bounded(0, 50).w == 0);
    CHECK(bounded(UINT_MAX, UINT_MAX).w <= maxSide);
    CHECK(bounded(50000, 1).h == 1);
    CHECK(bounded(1000, 500, 200).h == 100);
    for (unsigned w : {1u, 100u, 1920u, 16384u, 65536u, UINT_MAX}) {
        for (unsigned h : {1u, 2160u, 32000u, UINT_MAX}) {
            auto size = bounded(w, h);
            CHECK(size.w && size.h && size.w <= maxSide && size.h <= maxSide &&
                  uint64_t(size.w) * size.h <= maxPixels);
        }
    }
    Range r{0, 10};
    r.set(true, 30, 10);
    CHECK(r.start == 9.9);
    r.set(true, -2, 10);
    CHECK(r.start == 0.);
    r.set(false, -2, 10);
    CHECK(r.end == .1);
    r.set(false, 50, 10);
    CHECK(r.end == 10.);
    r = {0, .05};
    r.set(true, 1, .05);
    CHECK(r.start == 0.);
}

static void save(const Path& path, const void* value, DWORD length) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    DWORD bytes{};
    CHECK(file != INVALID_HANDLE_VALUE);
    CHECK(WriteFile(file, value, length, &bytes, nullptr) && bytes == length);
    CloseHandle(file);
}

static void readers(const Path& base) {
    Path text = base + L"\\test.txt", bad = base + L"\\bad.png", zip = base + L"\\test.zip";
    Path image = base + L"\\sample.png", u16 = base + L"\\utf16.txt", binary = base + L"\\binary";
    const char test[] = "\xef\xbb\xbf"
                        "Espa\xc3\xb1ol\nTest";
    const wchar_t unicode[] = L"\xfeff日本語\r\nTest";
    save(text, test, sizeof(test) - 1);
    save(u16, unicode, sizeof(unicode) - 2);
    save(bad, test, sizeof(test) - 1);
    save(binary, "\x00\x01\x03", 3);
    save(zip, "corrupt", 7);
    CHECK(load({nullptr, 1, text})->text == L"Español\r\nTest");
    CHECK(load({nullptr, 1, u16})->text == L"日本語\r\nTest");
    CHECK(load({nullptr, 1, bad})->kind == Kind::info);
    CHECK(load({nullptr, 1, binary})->kind == Kind::info);
    CHECK(load({nullptr, 1, zip})->kind == Kind::info);
    CHECK(load({nullptr, 1, base})->kind == Kind::folder);
    CHECK(load({nullptr, 1, base})->text.find(L"test.txt") != Path::npos);
    CHECK(load({nullptr, 1, base + L"\\missing.txt"})->kind == Kind::info);
    Gdiplus::Bitmap sample(400, 200);
    CHECK(savePng(sample, image));
    Gdiplus::Bitmap other(20, 10);
    CHECK(!savePng(other, image));
    auto photo = load({nullptr, 1, image});
    CHECK(photo->bitmap && photo->width == 400 && photo->height == 200);
    auto thumb = load({nullptr, 2, image, 0, false, true});
    CHECK(thumb->bitmap && thumb->bitmap->GetWidth() == 224 && thumb->bitmap->GetHeight() == 112);
    for (auto& file : {text, bad, zip, image, u16, binary})
        CHECK(DeleteFileW(file.c_str()));
}

static bool hdrFixture(const Path& path) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat128bppRGBAFloat;
    std::vector<float> pixels(128 * 64 * 4, 1.f);
    for (unsigned i = 0; i < 128 * 64; ++i)
        pixels[4 * i] = 4.f;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&factory))) &&
           SUCCEEDED(factory->CreateStream(&stream)) &&
           SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
           SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatWmp, nullptr, &enc)) &&
           SUCCEEDED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
           SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
           SUCCEEDED(frame->SetSize(128, 64)) && SUCCEEDED(frame->SetPixelFormat(&fmt)) &&
           fmt == GUID_WICPixelFormat128bppRGBAFloat &&
           SUCCEEDED(frame->WritePixels(64, 128 * 16, 128 * 64 * 16, reinterpret_cast<BYTE*>(pixels.data()))) &&
           SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
}

static void gpu(const Path& temp) {
    auto path = temp + L"\\linear.jxr";
    CHECK(hdrFixture(path));
    auto image = load({nullptr, 0, path});
    CHECK(image->bitmap && !image->linear.empty());
    if (!image->linear.empty()) CHECK(image->linear[0] > 0x4000);
    HWND parent = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 320, 200, nullptr, nullptr, nullptr, nullptr);
    auto host = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_DISABLED, 0, 0, 320, 200, parent, nullptr, nullptr,
                              nullptr);
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR display, HDC, LPRECT, LPARAM) -> BOOL {
            printf("HDR display active: %s\n", hdrDisplay(display) ? "yes" : "no");
            return TRUE;
        },
        0);
    {
        HdrView view;
        if (image->linear.empty()) {
            image->bitmap = std::make_unique<Gdiplus::Bitmap>(128, 64);
            image->linear.resize(128 * 64 * 4, 0x4000);
        }
        CHECK(view.init(host, *image));
        CHECK(view.present({0, 0, 320, 200}, {0, 20, 320, 180}));
        CHECK(view.present({0, 0, 640, 400}, {-100, 0, 740, 400}));
    }
    DestroyWindow(parent);
    CHECK(DeleteFileW(path.c_str()));
}

static void imageDetailTests(const Path& dir) {
    auto read = [&](const Path& name, Extent viewport = {}, std::shared_ptr<Task> detail = {}) {
        Request req{nullptr, 1, dir + L"\\" + name, 0, true};
        req.viewport = viewport;
        req.task = std::move(detail);
        return load(req);
    };
    auto sample = [](const Content& item, int x, int y) {
        Gdiplus::Color color(0, 0, 0, 0);
        if (item.bitmap) item.bitmap->GetPixel(x, y, &color);
        return color;
    };
    auto detail = std::make_shared<Task>();
    detail->type = Task::detail;
    detail->w = 100;
    detail->h = 24;
    detail->source = {.25f, .125f, .255f, .5f};
    auto base = read(L"panorama.png", {960, 640});
    CHECK(base->width == 20000 && base->reduced && base->previewOnly && base->bitmap &&
          base->bitmap->GetWidth() <= 1200);
    auto region = read(L"panorama.png", {}, detail);
    CHECK(region->bitmap && region->bitmap->GetWidth() == 100 &&
          sample(*region, 99, 23).GetValue() == 0xffd23411);
    auto copy = read(L"panorama.png");
    CHECK(copy->reduced && !copy->previewOnly && copy->bitmap && copy->bitmap->GetWidth() == maxSide);

    // Inverse mapping for mirrored and rotated JPEGs. All four corners must be inside the colored patch.
    for (int i = 1; i <= 8; ++i) {
        auto file = L"oriented" + std::to_wstring(i) + L".jpg";
        auto thumb = read(file, {960, 640});
        CHECK(thumb->bitmap && thumb->width == (i >= 5 ? 64u : 20000u) && thumb->reduced);
        bool flipX = i == 2 || i == 3 || i == 7 || i == 8, flipY = i == 3 || i == 4 || i == 6 || i == 7;
        Box area{flipX ? .745f : .25f, flipY ? .5f : .125f, flipX ? .75f : .255f, flipY ? .875f : .5f};
        detail->source = i >= 5 ? Box{area.t, area.l, area.b, area.r} : area;
        detail->w = i >= 5 ? 24 : 100;
        detail->h = i >= 5 ? 100 : 24;
        auto patch = read(file, {}, detail);
        CHECK(patch->bitmap && patch->bitmap->GetWidth() == detail->w &&
              patch->bitmap->GetHeight() == detail->h);
        for (auto x : {0u, detail->w - 1})
            for (auto y : {0u, detail->h - 1}) {
                auto color = sample(*patch, x, y);
                CHECK(color.GetRed() > 190 && color.GetGreen() < 80 && color.GetBlue() < 40);
            }
    }
    auto svg = read(L"detail.svg", {640, 480});
    CHECK(svg->previewOnly && svg->bitmap && svg->bitmap->GetWidth() == 480 && svg->width == 2048);
    detail->w = 200;
    detail->h = 100;
    detail->source = {.25f, .50f, .26f, .505f};
    auto enlarged = read(L"detail.svg", {}, detail);
    CHECK(sample(*enlarged, 10, 50).GetValue() == 0xffdb5424 && sample(*enlarged, 30, 50).GetAlpha() == 0);
    detail->source = {.4f, .5f, .4f, .75f};
    CHECK(!read(L"detail.svg", {}, detail)->bitmap && !read(L"panorama.png", {}, detail)->bitmap);
    detail->source = {0, 0, 1, 1};
    detail->w = 4096;
    detail->h = 4096;
    CHECK(!read(L"panorama.png", {}, detail)->bitmap && !read(L"detail.svg", {}, detail)->bitmap);
    auto jpeg = read(L"linear.jpg", {380, 280});
    CHECK(jpeg->previewOnly && sample(*jpeg, 200, 150).GetRed() == 137);
    auto png = read(L"linear.png");
    auto alpha = sample(*png, 400, 300);
    CHECK(alpha.GetAlpha() == 128 && std::abs(int(alpha.GetRed()) - 137) <= 2);
    detail->source = {.25f, .25f, .75f, .75f};
    detail->w = 400;
    detail->h = 300;
    auto corrected = read(L"linear.jpg", {}, detail);
    CHECK(sample(*corrected, 200, 150).GetRed() == 137);
    CHECK(sample(*read(L"bad-profile.png"), 400, 300).GetAlpha() == 128);
    printf("IMAGE_DETAIL_TESTS_COMPLETE\n");
}

static void integration(const Path& dir, const Path& temp) {
    imageDetailTests(dir);
    auto read = [&](const wchar_t* name, unsigned page = 0) {
        return load({nullptr, 1, dir + L"\\" + name, page});
    };
    Request preview{nullptr, 1, dir + L"\\photo.jpg"};
    preview.viewport = {300, 170};
    auto half = load(preview), full = read(L"photo.jpg");
    CHECK(half->previewOnly && half->width == 640 && half->bitmap && half->bitmap->GetWidth() == 320);
    CHECK(!full->previewOnly && full->bitmap && full->bitmap->GetWidth() == 640);
    auto hdrPhoto = read(L"gainmap.jpg");
    CHECK(hdrPhoto->bitmap && hdrPhoto->linear.size() == 640 * 360 * 4);
    CHECK(std::any_of(hdrPhoto->linear.begin(), hdrPhoto->linear.end(), [](USHORT a) { return a > 0x3c00; }));
    auto invalid = read(L"invalid.jpg");
    CHECK(invalid->bitmap && invalid->linear.empty());
    auto paired = read(L"paired.jpg"), ordinary = read(L"photo.jpg");
    CHECK(paired->bitmap && paired->autoplay && !paired->companion.empty());
    CHECK(ordinary->bitmap && !ordinary->autoplay && !ordinary->companion.empty());
    CHECK(read(L"test.msix")->text.find(L"AppxManifest.xml") != Path::npos);
    CHECK(read(L"eye.svg")->bitmap);
    CHECK(!read(L"sample.gif")->delays.empty());
    CHECK(read(L"two pages.pdf")->pages == 2);
    CHECK(read(L"two pages.pdf", 1)->bitmap);
    CHECK(webAddress(L"https://example.org/page") && !webAddress(L"file:///foo") &&
          !webAddress(L"javascript:test") && !webAddress(L"https://a@b/"));
    {
        Reading phrase;
        phrase.words = {{{}, L"Café", 0}, {{}, L"con", L'\n'}, {{}, L"leche", L' '}, {{}, L"café", L' '}};
        int first{}, last{};
        CHECK(phrase.find(L"CAFÉ con", -1, false, first, last) == 0 && first == 0 && last == 1);
        CHECK(phrase.find(L"café", -1, true, first, last) == 15 && first == 3);
        CHECK(phrase.find(L"", 0, false, first, last) == -1 &&
              phrase.find(L"leche", 2, true, first, last) == -1);
    }
    PdfSource cache;
    auto sample = dir + L"\\two pages.pdf";
    CHECK(cache.open(sample) == 2 && cache.open(sample) == 2);
    Content pageImage;
    float pw{}, ph{};
    auto pageBitmap = cache.render(0, maxSide, pageImage, pw, ph);
    auto detail = cache.tile(0, {0, 0, .5f, .5f}, pageImage.width, pageImage.height);
    CHECK(pageBitmap && detail && detail->GetWidth() == pageImage.width);
    if (pageBitmap) {
        Task ocr{};
        CHECK(captureText(*pageBitmap, ocr) && recognizeText(ocr) && !ocr.gray);
        CHECK(ocr.layer.selected(0, int(ocr.layer.words.size()) - 1).find(L"Light Preview") != Path::npos);
    }
    Request view{nullptr, 1, sample};
    view.viewport = {1100, 701};
    auto fitted = load(view);
    CHECK(fitted->pages == 2 && fitted->bitmap);
    CHECK(fitted->width == pageImage.width && fitted->height == pageImage.height);
    auto formRequest = view;
    formRequest.path = dir + L"\\form.pdf";
    auto form = load(formRequest);
    CHECK(form->bitmap && !form->directPdf);
    Reading exact;
    if (readPdfText(sample, 0, exact)) {
        CHECK(fitted->directPdf && fitted->bitmap && fitted->bitmap->GetHeight() == 701);
        view.viewport = {511, 300};
        view.pdfWidth = true;
        auto byWidth = load(view);
        CHECK(byWidth->directPdf && byWidth->bitmap && byWidth->bitmap->GetWidth() == 511 &&
              byWidth->bitmap->GetHeight() > 300 && byWidth->width == fitted->width &&
              byWidth->height == fitted->height);
        view.pdfWidth = false;
        view.viewport = {16000, 16000};
        auto large = load(view);
        CHECK(large->directPdf && large->bitmap &&
              uint64_t(large->bitmap->GetWidth()) * large->bitmap->GetHeight() <= maxPdfPixels);
        CHECK(!renderPdfRegion(sample, 0, {0, 0, 1, 1}, 4096, 4096));
        CHECK(!renderPdfRegion(sample, 0, {.8f, 0, .1f, 1}, 200, 100));
        CHECK(!renderPdfRegion(sample, 5, {0, 0, 1, 1}, 200, 100));
        auto slice = renderPdfRegion(sample, 0, {0, 0, 1, .5f}, 640, 400);
        CHECK(slice && slice->GetWidth() == 640 && slice->GetHeight() == 400);
        if (slice) {
            // The top half of this fixture contains black text on a white background.
            bool ink = false;
            for (int y = 30; y < 210 && !ink; y += 2)
                for (int x = 30; x < 410; x += 3) {
                    Gdiplus::Color c;
                    if (slice->GetPixel(x, y, &c) == Gdiplus::Ok && c.GetRed() < 100) {
                        ink = true;
                        break;
                    }
                }
            CHECK(ink);
        }
        printf("PDF_VIEW_OK\n");
        CHECK(exact.selected(0, int(exact.words.size()) - 1).find(L"Light Preview") != Path::npos);
        CHECK(!exact.links.empty() && exact.links.front().url == L"https://example.org/");
        CHECK(exact.links.size() == 2 && exact.links[1].page == 1 && exact.links[1].url.empty());
        CHECK(exact.selected(1, 0) == L"Light Preview" && exact.selected(-1, 0).empty());
        printf("PDF_TEXT_OK %zu words\n", exact.words.size());
    } else
        printf("No optional PDF layer available\n");
    auto pdf = dir + L"\\two pages.pdf", outPdf = temp + L"\\edited.pdf";
    std::atomic_bool cancel{true};
    PageEdits edits;
    edits[0].strokes.push_back({{{100, 100}, {400, 100}}, 0xfffa0010, 20.f, Tool::pen});
    edits[1].transforms = {{1}, {0, 0, 0, 800, 400}};
    CHECK(!writePdf(pdf, outPdf, edits, 2, cancel, nullptr));
    CHECK(GetFileAttributesW(outPdf.c_str()) == INVALID_FILE_ATTRIBUTES);
    cancel = false;
    CHECK(writePdf(pdf, outPdf, edits, 2, cancel, nullptr));
    CHECK(!writePdf(pdf, outPdf, edits, 2, cancel, nullptr));
    auto first = load({nullptr, 0, outPdf}), second = load({nullptr, 0, outPdf, 1});
    CHECK(first->pages == 2 && first->bitmap && second->bitmap);
    if (first->bitmap && second->bitmap) {
        Gdiplus::Color color;
        first->bitmap->GetPixel(200, 100, &color);
        CHECK(color.GetRed() > 200 && color.GetGreen() < 50);
        CHECK(abs(int(second->bitmap->GetWidth()) - 800) <= 2 &&
              abs(int(second->bitmap->GetHeight()) - 400) <= 2);
    }
    CHECK(DeleteFileW(outPdf.c_str()));
    for (auto name : {L"two pages.pdf", L"compressed.pdf"}) {
        auto source = dir + L"\\" + name;
        auto edited = dir + L"\\edited-" + name;
        auto original = load({nullptr, 1, source});
        for (auto& item : edits) {
            item.second.w = int(original->width);
            item.second.h = int(original->height);
        }
        cancel = true;
        CHECK(!revisePdf(source, edited, edits, 2, cancel));
        CHECK(GetFileAttributesW(edited.c_str()) == INVALID_FILE_ATTRIBUTES);
        cancel = false;
        CHECK(revisePdf(source, edited, edits, 2, cancel));
        CHECK(!revisePdf(source, edited, edits, 2, cancel));
        auto again = dir + L"\\second-" + name;
        CHECK(revisePdf(edited, again, {{0, edits[0]}}, 2, cancel));
        auto marked = load({nullptr, 1, edited});
        CHECK(marked->pages == 2 && marked->bitmap);
        if (marked->bitmap) {
            Gdiplus::Color ink;
            marked->bitmap->GetPixel(200, 100, &ink);
            CHECK(ink.GetRed() > 200 && ink.GetGreen() < 50);
        }
    }
    for (auto name : {L"invalid.pdf", L"signature.pdf"}) {
        auto rejected = temp + L"\\rejected.pdf";
        CHECK(!revisePdf(dir + L"\\" + name, rejected, edits, 2, cancel));
        CHECK(GetFileAttributesW(rejected.c_str()) == INVALID_FILE_ATTRIBUTES);
    }
    CHECK(read(L"sample.docx")->text.find(L"Hello from Word") != Path::npos);
    CHECK(read(L"sample.xlsx")->text.find(L"Hello from Excel") != Path::npos);
    CHECK(read(L"test.zip")->text.find(L"light.txt") != Path::npos);
    CHECK(read(L"silence.wav")->kind == Kind::media);
    CHECK(read(L"test.mp4")->kind == Kind::media);
    Task frame{};
    frame.type = Task::videoFrame;
    frame.duration = 7;
    frame.seconds = 3;
    CHECK(timelineSample(dir + L"\\test.mp4", frame) && frame.image && frame.image->GetWidth() <= 224 &&
          frame.image->GetHeight() <= 140);
    Task audio{};
    audio.type = Task::wave;
    audio.duration = 8;
    CHECK(timelineSample(dir + L"\\silence.wav", audio) && audio.peaks.size() == 768 &&
          *std::max_element(audio.peaks.begin(), audio.peaks.end()) == 0);
    audio.peaks.clear();
    CHECK(timelineSample(dir + L"\\impulse.wav", audio) && !audio.peaks.empty() &&
          *std::max_element(audio.peaks.begin(), audio.peaks.end()) > 120);
    audio.cancelled = true;
    CHECK(!timelineSample(dir + L"\\silence.wav", audio));
    Task selected{};
    selected.type = Task::wave;
    selected.duration = 7;
    // The system source can enumerate tracks in either order.
    unsigned audible = 2;
    for (unsigned i = 0; i < 2; ++i) {
        selected.audioIndex = i;
        selected.peaks.clear();
        CHECK(timelineSample(dir + L"\\tracks.m4a", selected) && !selected.peaks.empty());
        if (!selected.peaks.empty() && *std::max_element(selected.peaks.begin(), selected.peaks.end()) > 1) {
            CHECK(audible == 2);
            audible = i;
        }
    }
    CHECK(audible < 2);
    selected.audioIndex = 2;
    CHECK(!timelineSample(dir + L"\\tracks.m4a", selected));
    CHECK(copyRange(dir + L"\\tracks.m4a", dir + L"\\track-two.m4a", {1.28, 3.84}, false, audible));
    Task portrait{};
    portrait.type = Task::videoFrame;
    portrait.duration = 7;
    portrait.seconds = 1.2;
    CHECK(timelineSample(dir + L"\\portrait.mp4", portrait) && portrait.image &&
          portrait.image->GetHeight() == 140 && portrait.image->GetWidth() == 79);
    auto output = dir + L"\\copy.wav";
    CHECK(copyRange(dir + L"\\impulse.wav", output, {1., 3.}, false));
    CHECK(!copyRange(dir + L"\\impulse.wav", output, {2., 4.}, false));
    CHECK(!copyRange(dir + L"\\aligned.mp4", dir + L"\\bad-cut.mp4", {1.31, 3.}, true));
    CHECK(GetFileAttributesW((dir + L"\\bad-cut.mp4").c_str()) == INVALID_FILE_ATTRIBUTES);
    CHECK(copyRange(dir + L"\\aligned.mp4", dir + L"\\copy.mp4", {1., 3.}, true));
    CHECK(copyRange(dir + L"\\aligned.m4a", dir + L"\\copy.m4a", {1.28, 3.84}, false));
    CHECK(copyRange(dir + L"\\aligned-av.mp4", dir + L"\\copy-av.mp4", {0., 8. / 3}, true));
    for (bool video : {false, true}) {
        auto source = dir + (video ? L"\\test.mp4" : L"\\silence.wav");
        auto out = temp + (video ? L"\\cut.mp4" : L"\\cut.m4a");
        trim(nullptr, source, out, {1., 3.}, video);
        WIN32_FILE_ATTRIBUTE_DATA attrs{};
        CHECK(GetFileAttributesExW(out.c_str(), GetFileExInfoStandard, &attrs) && attrs.nFileSizeLow > 256);
        if (GetFileAttributesW(out.c_str()) != INVALID_FILE_ATTRIBUTES) {
            wprintf(L"Trimmed %s %lu bytes\n", video ? L"video" : L"audio", attrs.nFileSizeLow);
            CopyFileW(out.c_str(), (dir + (video ? L"\\result.mp4" : L"\\result.m4a")).c_str(), TRUE);
            DeleteFileW(out.c_str());
        }
    }
}

int wmain(int argc, wchar_t** argv) {
    if (FAILED(RoInitialize(argc == 3 ? RO_INIT_SINGLETHREADED : RO_INIT_MULTITHREADED))) return 2;
    Gdiplus::GdiplusStartupInput init;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &init, nullptr) != Gdiplus::Ok) return 2;
    wchar_t dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, dir);
    auto base = Path(dir) + format(L"LightPreview-%lu-%llu", GetCurrentProcessId(), GetTickCount64());
    if (!CreateDirectoryW(base.c_str(), nullptr)) return 2;
    core();
    readers(base);
    attachmentTests();
    markupTests();
    if (argc == 3 && View(argv[1]) == L"--model") {
        auto photo = load({nullptr, 1, argv[2]});
        CHECK(photo->bitmap && predictSubject(*photo->bitmap, 0, 0, false));
    } else if (argc == 2 && View(argv[1]) == L"--gpu")
        gpu(base);
    else if (argc == 2)
        integration(argv[1], base);
    CHECK(RemoveDirectoryW(base.c_str()));
    Gdiplus::GdiplusShutdown(token);
    RoUninitialize();
    printf("TEST_%s %u checks\n", failures ? "FAILED" : "OK", checks);
    return failures ? 1 : 0;
}
