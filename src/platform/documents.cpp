#include "windows.h"
#include <msopc.h>
#include <xmllite.h>

namespace lp {
namespace {
constexpr unsigned maxEntries = 2000;
constexpr unsigned maxXml = 8 * 1024 * 1024;

Path decode(const char* data, int n, UINT codepage) {
    if (n <= 0) return {};
    int len = MultiByteToWideChar(codepage, MB_ERR_INVALID_CHARS, data, n, nullptr, 0);
    if (len <= 0) return {};
    Path result(size_t(len), L'\0');
    MultiByteToWideChar(codepage, MB_ERR_INVALID_CHARS, data, n, result.data(), len);
    return result;
}

bool textFile(IStream* stream, Content& content) {
    std::vector<char> bytes(maxText + 1);
    ULONG read{};
    if (FAILED(stream->Read(bytes.data(), ULONG(bytes.size()), &read))) return false;
    if (!read) return content.kind == Kind::text;
    if (read > maxText) {
        content.note = tr(L"First 512 KB", L"Primeros 512 KB");
        read = maxText;
    }
    auto raw = reinterpret_cast<const unsigned char*>(bytes.data());
    Path lines;
    if (read >= 2 && ((raw[0] == 255 && raw[1] == 254) || (raw[0] == 254 && raw[1] == 255))) {
        for (UINT i = 2; i + 1 < read; i += 2)
            lines += wchar_t(raw[0] == 255 ? raw[i] | raw[i + 1] << 8 : raw[i] << 8 | raw[i + 1]);
    } else {
        if (memchr(bytes.data(), 0, read)) return false;
        int skip = read >= 3 && !memcmp(raw, "\xef\xbb\xbf", 3) ? 3 : 0;
        if (read == maxText)
            while (read && (raw[read] & 192) == 128)
                --read;
        lines = decode(bytes.data() + skip, int(read) - skip, CP_UTF8);
        if (lines.empty() && !skip) lines = decode(bytes.data(), int(read), 1252);
    }
    if (content.kind == Kind::info && std::any_of(lines.begin(), lines.end(), [](wchar_t c) {
            return c < 32 && c != '\t' && c != '\r' && c != '\n';
        }))
        return false;
    wchar_t prev{};
    for (wchar_t c : lines) {
        if (c == '\n' && prev != '\r') content.text += L'\r';
        if (prev == '\r' && c != '\n') content.text += L'\n';
        content.text += c ? c : L' ';
        prev = c;
    }
    if (prev == '\r') content.text += L'\n';
    content.kind = Kind::text;
    return true;
}

unsigned short u16(const BYTE* p) {
    return static_cast<unsigned short>(p[0] | p[1] << 8);
}
unsigned u32(const BYTE* p) {
    return u16(p) | (unsigned(u16(p + 2)) << 16);
}
bool exact(IStream* s, void* p, ULONG size) {
    ULONG n{};
    return SUCCEEDED(s->Read(p, size, &n)) && n == size;
}
bool archive(IStream* stream, Content& content) {
    STATSTG stat{};
    if (FAILED(stream->Stat(&stat, STATFLAG_NONAME))) return false;
    auto size = stat.cbSize.QuadPart;
    if (size < 22) return false;
    std::vector<BYTE> tail(size_t(std::min<ULONGLONG>(size, 65557)));
    LARGE_INTEGER offset{};
    offset.QuadPart = -LONGLONG(tail.size());
    if (FAILED(stream->Seek(offset, STREAM_SEEK_END, nullptr)) ||
        !exact(stream, tail.data(), ULONG(tail.size())))
        return false;
    size_t i = tail.size() - 22;
    while (u32(&tail[i]) != 0x06054b50 || i + 22 + u16(&tail[i + 20]) != tail.size()) {
        if (!i) return false;
        --i;
    }
    unsigned count = u16(&tail[i + 10]);
    offset.QuadPart = u32(&tail[i + 16]);
    if (ULONGLONG(offset.QuadPart) + u32(&tail[i + 12]) > size ||
        FAILED(stream->Seek(offset, STREAM_SEEK_SET, nullptr)))
        return false;
    Path listing;
    for (unsigned entry = 0; entry < count; ++entry) {
        if (entry == maxEntries || listing.size() > maxText) {
            listing += L"…";
            break;
        }
        BYTE b[46];
        if (!exact(stream, b, sizeof b) || u32(b) != 0x02014b50) return false;
        UINT len = u16(b + 28);
        std::vector<char> name(len);
        if (!len || !exact(stream, name.data(), len) || memchr(name.data(), 0, len)) return false;
        auto path = decode(name.data(), len, (u16(b + 8) & 2048) ? CP_UTF8 : 437);
        listing += displaySize(u32(b + 24)) + L"\t" + path + L"\r\n";
        offset.QuadPart = u16(b + 30) + u16(b + 32);
        if (FAILED(stream->Seek(offset, STREAM_SEEK_CUR, nullptr))) return false;
    }
    content.note = format(tr(L"%u entries", L"%u elementos"), count);
    content.text = std::move(listing);
    return true;
}

struct Office {
    ComPtr<IOpcFactory> factory;
    ComPtr<IOpcPartSet> parts;
    std::vector<Path> strings;
    unsigned remaining = maxXml;
    bool read(const wchar_t* name, Path& out, bool shared = false) {
        ComPtr<IOpcPartUri> uri;
        ComPtr<IOpcPart> part;
        ComPtr<IStream> stream;
        ComPtr<IXmlReader> xml;
        STATSTG info{};
        if (FAILED(factory->CreatePartUri(name, &uri)) || FAILED(parts->GetPart(uri.Get(), &part)) ||
            FAILED(part->GetContentStream(&stream)) || FAILED(stream->Stat(&info, STATFLAG_NONAME)) ||
            info.cbSize.QuadPart > remaining || FAILED(CreateXmlReader(IID_PPV_ARGS(&xml), nullptr)) ||
            FAILED(xml->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) ||
            FAILED(xml->SetProperty(XmlReaderProperty_MaxElementDepth, 128)) ||
            FAILED(xml->SetInput(stream.Get())))
            return false;
        remaining -= info.cbSize.LowPart;
        XmlNodeType node{};
        bool text = false, index = false;
        Path value;
        while (out.size() < maxText && strings.size() < 100000 && xml->Read(&node) == S_OK) {
            LPCWSTR label{};
            if (node == XmlNodeType_Element || node == XmlNodeType_EndElement) {
                if (FAILED(xml->GetLocalName(&label, nullptr))) return false;
                View tag(label);
                if (node == XmlNodeType_Element) {
                    if (tag == L"c") {
                        index = xml->MoveToAttributeByName(L"t", nullptr) == S_OK &&
                                SUCCEEDED(xml->GetValue(&label, nullptr)) && View(label) == L"s";
                        xml->MoveToElement();
                    }
                    if (tag == L"br") out += L"\r\n";
                    if (tag == L"tab") out += L'\t';
                    text = tag == L"t" || tag == L"v";
                } else {
                    text = false;
                    if (tag == L"si" && shared) {
                        strings.push_back(std::move(value));
                        value.clear();
                    }
                    if (tag == L"c") out += L'\t';
                    if (tag == L"row" || tag == L"p") out += L"\r\n";
                }
            } else if (node == XmlNodeType_Text && text && SUCCEEDED(xml->GetValue(&label, nullptr))) {
                if (shared)
                    value += label;
                else if (index) {
                    auto n = wcstoul(label, nullptr, 10);
                    if (n < strings.size()) out += strings[n];
                } else
                    out += label;
            }
        }
        return true;
    }
    bool preview(IStream* stream, Content& content) {
        ComPtr<IOpcPackage> package;
        if (FAILED(CoCreateInstance(__uuidof(OpcFactory), nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&factory))) ||
            FAILED(factory->ReadPackageFromStream(stream, OPC_READ_DEFAULT, &package)) ||
            FAILED(package->GetPartSet(&parts)))
            return false;
        auto& out = content.text;
        if (!read(L"/word/document.xml", out)) {
            read(L"/xl/sharedStrings.xml", out, true);
            for (int n = 1; n <= 100 && out.size() < maxText; ++n) {
                if (!read(format(L"/ppt/slides/slide%d.xml", n).c_str(), out) &&
                    !read(format(L"/xl/worksheets/sheet%d.xml", n).c_str(), out))
                    break;
                out += L"\r\n";
            }
        }
        content.note = tr(L"Text excerpt", L"Extracto de texto");
        return !out.empty();
    }
};
} // namespace
bool readDocument(const Path& path, Content& content) {
    ComPtr<IStream> stream;
    if (FAILED(
            SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &stream)))
        return false;
    if (content.kind == Kind::office) {
        if (Office{}.preview(stream.Get(), content)) return true;
        content.kind = Kind::archive;
    }
    if (content.kind == Kind::archive) return archive(stream.Get(), content);
    return textFile(stream.Get(), content);
}
} // namespace lp
