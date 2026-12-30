#include "attachments.h"
#include <ole2.h>

namespace lp {
namespace {
constexpr DWORD budget = 64 * 1024 * 1024;
constexpr unsigned limit = 16;

struct Medium {
    STGMEDIUM data{};
    ~Medium() {
        if (data.tymed) ReleaseStgMedium(&data);
    }
    bool get(IDataObject* object, UINT id, LONG index = -1, DWORD kinds = TYMED_HGLOBAL) {
        FORMATETC format{CLIPFORMAT(id), nullptr, DVASPECT_CONTENT, index, kinds};
        return id && SUCCEEDED(object->GetData(&format, &data)) && (data.tymed & kinds);
    }
};
struct Locked {
    HGLOBAL handle;
    void* bytes;
    explicit Locked(HGLOBAL h) : handle(h), bytes(GlobalLock(h)) {}
    ~Locked() {
        if (bytes) GlobalUnlock(handle);
    }
};
bool copyContents(STGMEDIUM& src, HANDLE dest, DWORD& remaining) {
    auto write = [&](const void* bytes, DWORD size) {
        DWORD done{};
        if (size > remaining || !WriteFile(dest, bytes, size, &done, nullptr) || size != done) return false;
        remaining -= done;
        return true;
    };
    if (src.tymed == TYMED_HGLOBAL) {
        auto n = GlobalSize(src.hGlobal);
        Locked block(src.hGlobal);
        return block.bytes && n && n <= remaining && write(block.bytes, DWORD(n));
    }
    if (src.tymed != TYMED_ISTREAM || !src.pstm) return false;
    BYTE buffer[32768];
    DWORD before = remaining;
    for (;;) {
        ULONG n{};
        auto hr = src.pstm->Read(buffer, sizeof(buffer), &n);
        if (FAILED(hr) || n > sizeof(buffer) || !write(buffer, n)) return false;
        if (!n || hr == S_FALSE) return remaining < before;
    }
}
// CF_DIB has no file header. Accept the common packed 24/32-bit formats
// and let WIC handle the pixels through the regular BMP reader.
bool bitmapHeader(HGLOBAL memory, HANDLE file, DWORD& remaining) {
    auto size = GlobalSize(memory);
    if (size < sizeof(BITMAPINFOHEADER) || size > remaining - sizeof(BITMAPFILEHEADER)) return false;
    Locked block(memory);
    auto info = static_cast<const BITMAPINFOHEADER*>(block.bytes);
    if (!info || info->biSize < sizeof(BITMAPINFOHEADER) || info->biSize >= size || info->biClrUsed ||
        (info->biBitCount != 24 && info->biBitCount != 32) ||
        (info->biCompression != BI_RGB && info->biCompression != BI_BITFIELDS))
        return false;
    BITMAPFILEHEADER head{};
    head.bfType = 0x4d42;
    head.bfSize = DWORD(size + sizeof(head));
    head.bfOffBits = sizeof(head) + info->biSize;
    if (info->biCompression == BI_BITFIELDS && info->biSize == sizeof(BITMAPINFOHEADER)) head.bfOffBits += 12;
    DWORD n{};
    remaining -= sizeof(head);
    return head.bfOffBits < head.bfSize && WriteFile(file, &head, sizeof(head), &n, nullptr) &&
           n == sizeof(head);
}

bool markInternet(const Path& path) {
    HANDLE file =
        CreateFileW((path + L":Zone.Identifier").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    constexpr char zone[] = "[ZoneTransfer]\r\nZoneId=3\r\n";
    DWORD n{};
    bool ok = WriteFile(file, zone, sizeof(zone) - 1, &n, nullptr) && n == sizeof(zone) - 1;
    CloseHandle(file);
    return ok;
}
} // namespace

void Attachments::read(IDataObject* source, Selection& selection) {
    if (!source || !directory.empty()) return;
    Medium drop;
    if (drop.get(source, CF_HDROP)) {
        HDROP files = HDROP(drop.data.hGlobal);
        UINT count = DragQueryFileW(files, 0xffffffff, nullptr, 0);
        for (UINT i = 0; i < std::min(count, maxSelection); ++i) {
            wchar_t path[32768]{};
            if (DragQueryFileW(files, i, path, ARRAYSIZE(path)) && local(path))
                selection.files.emplace_back(path);
        }
        selection.limited = count > maxSelection;
        if (!selection.files.empty()) return;
    }
    Medium group;
    std::vector<FILEDESCRIPTORW> descriptors;
    if (group.get(source, RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW))) {
        auto n = GlobalSize(group.data.hGlobal);
        Locked block(group.data.hGlobal);
        auto files = static_cast<const FILEGROUPDESCRIPTORW*>(block.bytes);
        if (!files || n < sizeof(FILEGROUPDESCRIPTORW) ||
            files->cItems > (n - FIELD_OFFSET(FILEGROUPDESCRIPTORW, fgd)) / sizeof(FILEDESCRIPTORW))
            return;
        auto count = std::min(files->cItems, limit);
        descriptors.assign(files->fgd, files->fgd + count);
        selection.limited = files->cItems > count;
    }
    GUID guid{};
    wchar_t temp[MAX_PATH]{}, suffix[40]{};
    auto length = GetTempPathW(ARRAYSIZE(temp), temp);
    if (!length || length >= ARRAYSIZE(temp) || !local(temp) || FAILED(CoCreateGuid(&guid)) ||
        !StringFromGUID2(guid, suffix, ARRAYSIZE(suffix)))
        return;
    auto dir = Path(temp) + L"LightPreview-" + suffix;
    if (!CreateDirectoryW(dir.c_str(), nullptr)) return;
    directory = dir;
    DWORD remaining = budget;
    bool png = descriptors.empty();
    if (png) {
        descriptors.emplace_back();
        wcscpy_s(descriptors.back().cFileName, L"Clipboard.png");
    }
    for (size_t i = 0; i < descriptors.size() && remaining; ++i) {
        const auto& d = descriptors[i];
        if ((d.dwFlags & FD_FILESIZE) && (d.nFileSizeHigh || d.nFileSizeLow > remaining)) continue;
        auto len = wcsnlen_s(d.cFileName, MAX_PATH);
        if (!len || len == MAX_PATH) continue;
        auto name = View(d.cFileName, len);
        if (name.find_first_of(L"/\\:*?\"<>|\r\n") != View::npos || name.back() == L' ' ||
            name.back() == L'.' || !canOpen(name) || classify(name) == Kind::info)
            continue;
        Medium entry;
        bool dib = false;
        if (png) {
            if (!entry.get(source, RegisterClipboardFormatW(L"PNG"))) {
                if (!entry.get(source, CF_DIBV5) && !entry.get(source, CF_DIB)) continue;
                dib = true;
                name = L"Clipboard.bmp";
            }
        } else if (!entry.get(source, RegisterClipboardFormatW(CFSTR_FILECONTENTS), LONG(i),
                              TYMED_ISTREAM | TYMED_HGLOBAL))
            continue;
        auto path = dir + format(L"\\%u-", unsigned(i) + 1) + Path(name);
        HANDLE file =
            CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (file == INVALID_HANDLE_VALUE) continue;
        scratch.push_back(path);
        bool ok = (!dib || bitmapHeader(entry.data.hGlobal, file, remaining)) &&
                  copyContents(entry.data, file, remaining);
        CloseHandle(file);
        if (ok && markInternet(path)) selection.files.push_back(path);
    }
    selection.temporary = true;
}
Attachments::~Attachments() {
    for (auto& path : scratch)
        DeleteFileW(path.c_str());
    if (!directory.empty()) RemoveDirectoryW(directory.c_str());
}
} // namespace lp
