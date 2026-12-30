#include "markup.h"
#include <charconv>
#include <array>
#include <set>
extern "C" {
#include "../../third_party/puff/puff.h"
}

namespace lp {
namespace {
// Incremental PDF updates. Only follow the cross-reference chain and the page
// tree. Content streams, fonts and embedded files stay in the original bytes.
using Str = std::string;
using S = std::string_view;
using Dict = std::map<S, S>;
void require(bool ok) {
    if (!ok) throw E_FAIL;
}
bool white(char c) {
    return !c || c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}
bool digit(char c) {
    return c >= '0' && c <= '9';
}
int number(S s) {
    require(!s.empty());
    int i{};
    auto result = std::from_chars(s.data(), s.data() + s.size(), i);
    require(result.ec == std::errc() && result.ptr == s.data() + s.size());
    return i;
}
double real(S s) {
    require(!s.empty());
    double value{};
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    auto parse = std::from_chars(s.data(), s.data() + s.size(), value, std::chars_format::fixed);
    require(parse.ec == std::errc() && parse.ptr == s.data() + s.size() && std::abs(value) < 1e8);
    return value;
}
Str fmt(double v) {
    char b[48];
    // Use the same C locale as the flattened PDF writer.
    int n = sprintf_s(b, "%.5f", v);
    require(n > 0);
    while (n && b[n - 1] == '0')
        --n;
    if (n && b[n - 1] == '.') --n;
    return Str(b, size_t(n));
}
struct Reader {
    S s;
    size_t p{};
    void space() {
        while (p < s.size()) {
            if (white(s[p]))
                ++p;
            else if (s[p] == '%')
                while (p < s.size() && s[p] != '\n' && s[p] != '\r')
                    ++p;
            else
                break;
        }
    }
    S word() {
        space();
        if (p >= s.size()) return {};
        size_t start = p;
        char c = s[p++];
        if ((c == '<' || c == '>') && p < s.size() && s[p] == c)
            ++p;
        else if (c == '<') {
            p = s.find('>', p);
            require(p != S::npos);
            ++p;
        } else if (c == '(') {
            int depth = 1;
            while (depth) {
                require(p < s.size());
                char ch = s[p++];
                if (ch == '\\') {
                    require(p < s.size());
                    ++p;
                } else if (ch == '(')
                    ++depth;
                else if (ch == ')')
                    --depth;
            }
        } else if (c != '[' && c != ']' && c != '>') {
            while (p < s.size() && !white(s[p]) && S("()<>[]/%").find(s[p]) == S::npos)
                ++p;
        }
        return s.substr(start, p - start);
    }
    S value(int depth = 0) {
        require(depth < 48);
        space();
        size_t start = p;
        S t = word();
        require(!t.empty() && t != "]" && t != ">>");
        if (t == "[" || t == "<<") {
            S end = t == "[" ? "]" : ">>";
            for (;;) {
                space();
                if (s.substr(p, end.size()) == end) {
                    p += end.size();
                    break;
                }
                value(depth + 1);
            }
        } else if (digit(t.front())) {
            auto save = p;
            space();
            if (p < s.size() && digit(s[p])) {
                word();
                if (word() != "R") p = save;
            } else
                p = save;
        }
        return s.substr(start, p - start);
    }
    int integer() { return number(word()); }
};
Dict dictionary(S s) {
    Reader r{s};
    require(r.word() == "<<");
    Dict result;
    for (;;) {
        auto key = r.word();
        if (key == ">>") return result;
        require(!key.empty() && key[0] == '/' && key.find('#') == S::npos && result.size() < 8192);
        auto val = r.value();
        require(result.emplace(key, val).second);
    }
}
std::vector<S> list(S s) {
    Reader r{s};
    require(r.word() == "[");
    std::vector<S> result;
    for (;;) {
        r.space();
        require(r.p < s.size() && result.size() < 200001);
        if (s[r.p] == ']') return result;
        result.push_back(r.value());
    }
}
Str updated(Dict d, std::initializer_list<std::pair<S, S>> changes) {
    for (auto& a : changes)
        d[a.first] = a.second;
    Str out = "<<";
    for (auto& kv : d)
        if (!kv.second.empty()) {
            out += ' ';
            out += kv.first;
            out += ' ';
            out += kv.second;
        }
    return out + " >>";
}
struct Ref {
    int id{}, gen{};
};
Ref ref(S s) {
    Reader r{s};
    Ref v{r.integer(), r.integer()};
    require(v.id > 0 && v.gen >= 0 && v.gen < 65535 && r.word() == "R");
    return v;
}
struct Entry {
    int type{}, offset{}, index{};
};
using Bytes = std::vector<unsigned char>;
constexpr size_t budget = 32 * 1024 * 1024;
struct Document {
    S file;
    std::map<int, Entry> xref;
    std::map<int, Str> objects;
    std::set<int> sections, visited;
    size_t expanded{}, work{};
    int last{}, next{};
    S root, info, id;
    std::atomic_bool& cancel;
    explicit Document(S bytes, std::atomic_bool& stop) : file(bytes), cancel(stop) {}
    void check() { require(!cancel && ++work < 800000 && expanded <= budget); }
    Str stream(Reader& r, Dict d) {
        require(r.word() == "stream");
        if (r.p < r.s.size() && r.s[r.p] == '\r') ++r.p;
        if (r.p < r.s.size() && r.s[r.p] == '\n') ++r.p;
        int len = number(d["/Length"]);
        require(len > 0 && size_t(len) <= r.s.size() - r.p && size_t(len) <= budget);
        S bytes = r.s.substr(r.p, len);
        if (!d.count("/Filter")) {
            expanded += len;
            check();
            return Str(bytes);
        }
        require(d["/Filter"] == "/FlateDecode" && len > 6);
        auto data = reinterpret_cast<const unsigned char*>(bytes.data());
        require((data[0] & 15) == 8 && !(data[1] & 32) && (data[0] * 256 + data[1]) % 31 == 0);
        unsigned long n = 0, src = len - 6;
        require(puff(nullptr, &n, data + 2, &src) == 0 && n && n <= budget - expanded);
        expanded += n;
        Str raw(n, '\0');
        src = len - 6;
        require(puff(reinterpret_cast<unsigned char*>(raw.data()), &n, data + 2, &src) == 0 && n == raw.size());
        if (!d.count("/DecodeParms") || d["/DecodeParms"] == "null") return raw;
        auto parms = dictionary(d["/DecodeParms"]);
        if (!parms.count("/Predictor") || number(parms["/Predictor"]) == 1) return raw;
        auto mode = number(parms["/Predictor"]), cols = number(parms["/Columns"]);
        require(mode >= 10 && mode <= 15 && cols > 0 && cols <= 32 && raw.size() % (cols + 1) == 0);
        size_t out = 0;
        for (size_t i = 0; i < raw.size();) {
            int filter = raw[i++];
            require(filter >= 0 && filter <= 4);
            for (int col = 0; col < cols; ++col) {
                int a = col ? (unsigned char)raw[out - 1] : 0;
                int b = out >= size_t(cols) ? (unsigned char)raw[out - cols] : 0;
                int c = col && out >= size_t(cols) ? (unsigned char)raw[out - cols - 1] : 0;
                int pa = abs(b - c), pb = abs(a - c), pc = abs(a + b - 2 * c);
                int pred = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
                raw[out++] = char(raw[i++] + (filter == 0   ? 0
                                              : filter == 1 ? a
                                              : filter == 2 ? b
                                              : filter == 3 ? (a + b) / 2
                                                            : pred));
            }
        }
        raw.resize(out);
        return raw;
    }
    void record(int key, int type, int offset, int idx) {
        require(key >= 0 && key < 10000000 && type >= 0 && type <= 2 && offset >= 0 && idx >= 0 &&
                xref.size() < 500000);
        xref.emplace(key, Entry{type, offset, idx});
    }
    void index() {
        require(file.substr(0, 5) == "%PDF-" && file.find("/ByteRange") == S::npos);
        auto p = file.rfind("startxref");
        require(p != S::npos);
        int pos = last = Reader{file, p + 9}.integer();
        while (pos) {
            check();
            require(pos > 0 && size_t(pos) < file.size() && sections.size() < 64 &&
                    sections.insert(pos).second);
            Reader r{file, size_t(pos)};
            Dict d;
            auto first = r.word();
            if (first == "xref") {
                for (;;) {
                    auto start = r.word();
                    if (start == "trailer") break;
                    int from = number(start), n = r.integer();
                    require(from >= 0 && from < 10000000 && n > 0 && n <= 500000);
                    for (int i = 0; i < n; ++i) {
                        check();
                        int offset = r.integer(), gen = r.integer();
                        auto kind = r.word();
                        require(kind == "n" || kind == "f");
                        record(from + i, kind == "n" ? 1 : 0, offset, gen);
                    }
                }
                d = dictionary(r.value());
            } else {
                require(number(first) > 0 && r.integer() >= 0 && r.word() == "obj");
                d = dictionary(r.value());
                require(d["/Type"] == "/XRef");
                auto widths = list(d["/W"]);
                require(widths.size() == 3);
                Str data = stream(r, d);
                size_t at = 0;
                auto field = [&](int k) {
                    int len = number(widths[k]);
                    require(len >= 0 && len <= 8 && at + len <= data.size());
                    if (!len) return k == 0 ? 1 : 0;
                    uint64_t value = 0;
                    for (int j = 0; j < len; ++j)
                        value = (value << 8) | (unsigned char)data[at++];
                    require(value <= INT_MAX);
                    return int(value);
                };
                auto groups = d.count("/Index") ? list(d["/Index"]) : std::vector<S>{"0", d["/Size"]};
                require(groups.size() % 2 == 0);
                for (size_t g = 0; g < groups.size(); g += 2) {
                    int from = number(groups[g]), n = number(groups[g + 1]);
                    require(from >= 0 && from < 10000000 && n >= 0 && n <= 500000);
                    for (int i = 0; i < n; ++i) {
                        check();
                        int t = field(0), off = field(1), idx = field(2);
                        record(from + i, t, off, idx);
                    }
                }
            }
            require(!d.count("/Encrypt") && !d.count("/XRefStm"));
            if (root.empty()) root = d["/Root"];
            if (info.empty()) info = d["/Info"];
            if (id.empty()) id = d["/ID"];
            next = std::max(next, number(d["/Size"]));
            pos = d.count("/Prev") ? number(d["/Prev"]) : 0;
        }
        require(!xref.empty() && next > xref.rbegin()->first && next < 10000000 && !root.empty());
    }
    Reader direct(Ref key) {
        auto entry = xref.at(key.id);
        require(entry.type == 1 && entry.index == key.gen && size_t(entry.offset) < file.size());
        Reader r{file, size_t(entry.offset)};
        require(r.integer() == key.id && r.integer() == key.gen && r.word() == "obj");
        return r;
    }
    S get(S obj) {
        check();
        if (obj.empty() || obj.back() != 'R' || !digit(obj[0])) return obj;
        Ref key = ref(obj);
        auto entry = xref.at(key.id);
        if (entry.type == 1) return direct(key).value();
        require((entry.type == 2 || entry.type == 3) && key.gen == 0);
        int parent = entry.offset;
        auto where = objects.find(parent);
        if (where == objects.end()) {
            auto r = direct({parent, 0});
            auto d = dictionary(r.value());
            require(d["/Type"] == "/ObjStm");
            int count = number(d["/N"]), base = number(d["/First"]);
            auto data = stream(r, d);
            require(count > 0 && count <= 100000 && base > 0 && size_t(base) < data.size());
            where = objects.emplace(parent, std::move(data)).first;
            Reader names{S(where->second).substr(0, base)};
            for (int i = 0; i < count; ++i) {
                int idNum = names.integer(), off = names.integer();
                require(off >= 0 && size_t(off) + base < where->second.size());
                auto item = xref.find(idNum);
                if (item != xref.end() && item->second.type == 2 && item->second.offset == parent &&
                    item->second.index == i)
                    item->second = {3, parent, base + off};
            }
        }
        entry = xref.at(key.id);
        require(entry.type == 3);
        return Reader{where->second, size_t(entry.index)}.value();
    }
};

struct Box {
    double l, b, r, t;
    double width() const { return r - l; }
    double height() const { return t - b; }
    Str pdf() const { return "[" + fmt(l) + " " + fmt(b) + " " + fmt(r) + " " + fmt(t) + "]"; }
};
Box box(Document& doc, S value) {
    auto a = list(doc.get(value));
    require(a.size() == 4);
    Box v{real(a[0]), real(a[1]), real(a[2]), real(a[3])};
    require(v.width() > 0 && v.height() > 0);
    return v;
}
struct Geometry {
    Box area;
    int turn, w, h;
    std::pair<double, double> position(double x, double y) const {
        x /= w;
        y /= h;
        switch (turn) {
        case 1:
            return {area.l + y * area.width(), area.b + x * area.height()};
        case 2:
            return {area.r - x * area.width(), area.b + y * area.height()};
        case 3:
            return {area.r - y * area.width(), area.t - x * area.height()};
        default:
            return {area.l + x * area.width(), area.t - y * area.height()};
        }
    }
    void apply(const Transform& edit) {
        if (edit.turns) {
            turn = (turn + edit.turns + 4) % 4;
            std::swap(w, h);
            return;
        }
        require(edit.x >= 0 && edit.y >= 0 && edit.w > 0 && edit.h > 0 && edit.x <= w - edit.w &&
                edit.y <= h - edit.h);
        auto a = position(edit.x, edit.y), b = position(edit.x + edit.w, edit.y + edit.h);
        area = {std::min(a.first, b.first), std::min(a.second, b.second), std::max(a.first, b.first),
                std::max(a.second, b.second)};
        w = edit.w;
        h = edit.h;
    }
    Str matrix() const {
        auto a = position(0, h), b = position(w, h), c = position(0, 0);
        return fmt(b.first - a.first) + " " + fmt(b.second - a.second) + " " + fmt(c.first - a.first) + " " +
               fmt(c.second - a.second) + " " + fmt(a.first) + " " + fmt(a.second) + " cm\n";
    }
};
// RunLengthDecode is compact for the transparent space around sparse ink.
// Only the new marks become pixels, independent of the original page.
Str runs(const Bytes& data) {
    Str out;
    for (size_t i = 0; i < data.size();) {
        size_t j = i + 1;
        while (j < data.size() && j - i < 128 && data[j] == data[i])
            ++j;
        if (j - i >= 3) {
            out += char(257 - (j - i));
            out += char(data[i]);
            i = j;
            continue;
        }
        j = i;
        do {
            ++j;
        } while (j < data.size() && j - i < 128 &&
                 (j + 2 >= data.size() || data[j] != data[j + 1] || data[j] != data[j + 2]));
        out += char(j - i - 1);
        out.append(reinterpret_cast<const char*>(data.data() + i), j - i);
        i = j;
    }
    out += '\x80';
    return out;
}
struct Revision {
    Document& doc;
    HANDLE file;
    std::map<int, std::pair<DWORD, int>> offsets;
    DWORD pos{};
    unsigned pages{};
    void write(S s) {
        require(s.size() < 256 * 1024 * 1024 && pos < 1500000000);
        while (!s.empty()) {
            DWORD n = DWORD(std::min<size_t>(s.size(), 1024 * 1024)), done{};
            require(!doc.cancel && WriteFile(file, s.data(), n, &done, nullptr) && done == n);
            s.remove_prefix(n);
            pos += n;
        }
    }
    void begin(Ref key) {
        require(offsets.emplace(key.id, std::make_pair(pos, key.gen)).second);
        write(std::to_string(key.id) + " " + std::to_string(key.gen) + " obj\n");
    }
    Str stream(Str attributes, S data) {
        int n = doc.next++;
        begin({n, 0});
        write("<< " + attributes + " /Length " + std::to_string(data.size()) + " >>\nstream\n");
        write(data);
        write("\nendstream\nendobj\n");
        return std::to_string(n) + " 0 R";
    }
    Str overlay(const Geometry& g, const PageEdit& ink) {
        require(g.w <= 2800 && g.h <= 2800);
        Gdiplus::Bitmap page(g.w, g.h, PixelFormat32bppARGB);
        require(page.GetLastStatus() == Gdiplus::Ok);
        {
            Gdiplus::Graphics pen(&page);
            pen.Clear(Gdiplus::Color(0, 0, 0, 0));
            drawStrokes(pen, ink.strokes);
        }
        Bytes rgb(size_t(g.w) * g.h * 3), alpha(size_t(g.w) * g.h);
        Gdiplus::Rect rect(0, 0, g.w, g.h);
        Gdiplus::BitmapData pixels{};
        require(page.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &pixels) == Gdiplus::Ok);
        for (int y = 0; y < g.h; ++y) {
            auto row = static_cast<BYTE*>(pixels.Scan0) + ptrdiff_t(y) * pixels.Stride;
            for (int x = 0; x < g.w; ++x) {
                size_t i = size_t(y) * g.w + x;
                alpha[i] = row[4 * x + 3];
                if (alpha[i]) {
                    rgb[3 * i] = row[4 * x + 2];
                    rgb[3 * i + 1] = row[4 * x + 1];
                    rgb[3 * i + 2] = row[4 * x];
                }
            }
        }
        page.UnlockBits(&pixels);
        Str image = "/Type /XObject /Subtype /Image /Width " + std::to_string(g.w) + " /Height " +
                    std::to_string(g.h) + " /BitsPerComponent 8 /Filter /RunLengthDecode /ColorSpace ";
        auto mask = stream(image + "/DeviceGray", runs(alpha));
        return stream(image + "/DeviceRGB /SMask " + mask, runs(rgb));
    }
    void edit(Ref key, Dict page, const Dict& defaults, const PageEdit& ink) {
        auto inherited = [&](S name) -> S {
            auto it = defaults.find(name);
            return it == defaults.end() ? S{} : doc.get(it->second);
        };
        auto media = box(doc, inherited("/MediaBox"));
        if (!inherited("/CropBox").empty()) {
            auto crop = box(doc, inherited("/CropBox"));
            media = {std::max(media.l, crop.l), std::max(media.b, crop.b), std::min(media.r, crop.r),
                     std::min(media.t, crop.t)};
        }
        int rot = inherited("/Rotate").empty() ? 0 : number(inherited("/Rotate"));
        require(rot % 90 == 0 && media.width() > 0 && media.height() > 0 && ink.w > 0 && ink.h > 0);
        Geometry geometry{media, ((rot / 90) % 4 + 4) % 4, ink.w, ink.h};
        for (auto& t : ink.transforms)
            geometry.apply(t);
        Str rotation = std::to_string(geometry.turn * 90), crop = geometry.area.pdf(), resources, contents;
        page["/CropBox"] = crop;
        page["/Rotate"] = rotation;
        if (!ink.strokes.empty()) {
            auto original = inherited("/Resources");
            Dict res = original.empty() ? Dict{} : dictionary(original);
            Dict images = res.count("/XObject") ? dictionary(doc.get(res["/XObject"])) : Dict{};
            Str name = "/LPInk";
            while (images.count(name)) {
                require(name.size() < 128);
                name += 'x';
            }
            auto image = overlay(geometry, ink);
            auto objectDict = updated(images, {{name, image}});
            resources = updated(res, {{"/XObject", objectDict}});
            page["/Resources"] = resources;
            S old = page["/Contents"];
            Str prior;
            if (!old.empty() && old != "null") {
                auto value = doc.get(old);
                if (value.substr(0, 1) == "[")
                    prior = Str(value.substr(1, value.size() - 2));
                else {
                    ref(old);
                    prior = Str(old);
                }
            }
            auto prefix = stream("", "q\n");
            auto suffix = stream("", "\nQ\nq\n" + geometry.matrix() + name + " Do\nQ\n");
            contents = "[" + prefix + " " + prior + " " + suffix + "]";
            page["/Contents"] = contents;
        }
        begin(key);
        write(updated(page, {}));
        write("\nendobj\n");
    }
    void visit(S node, Dict defaults, const PageEdits& edits, int depth = 0) {
        doc.check();
        require(depth <= 64);
        auto key = ref(node);
        require(doc.visited.insert(key.id).second);
        auto d = dictionary(doc.get(node));
        for (S name : {"/MediaBox", "/CropBox", "/Rotate", "/Resources"})
            if (d.count(name)) defaults[name] = d[name];
        if (d["/Type"] == "/Pages") {
            for (auto child : list(doc.get(d["/Kids"])))
                visit(child, defaults, edits, depth + 1);
            return;
        }
        require(d["/Type"] == "/Page");
        auto item = edits.find(pages++);
        if (item != edits.end()) edit(key, d, defaults, item->second);
    }
    void finish() {
        auto start = pos;
        write("xref\n");
        for (auto& pair : offsets) {
            char entry[80]{};
            sprintf_s(entry, "%d 1\n%010lu %05d n \n", pair.first, pair.second.first, pair.second.second);
            write(entry);
        }
        write("trailer\n<< /Size " + std::to_string(doc.next) + " /Prev " + std::to_string(doc.last) +
              " /Root ");
        write(doc.root);
        if (!doc.id.empty()) {
            write(" /ID ");
            write(doc.id);
        }
        if (!doc.info.empty()) {
            write(" /Info ");
            write(doc.info);
        }
        write(" >>\nstartxref\n" + std::to_string(start) + "\n%%EOF\n");
    }
};
} // namespace
bool revisePdf(const Path& from, const Path& out, const PageEdits& edits, unsigned count,
               std::atomic_bool& cancel) {
    HANDLE src = CreateFileW(from.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (src == INVALID_HANDLE_VALUE) return false;
    bool ok = false;
    HANDLE target = INVALID_HANDLE_VALUE;
    try {
        LARGE_INTEGER size{};
        require(!cancel && GetFileSizeEx(src, &size) && size.QuadPart > 0 &&
                size.QuadPart <= 128 * 1024 * 1024);
        Str data(size_t(size.QuadPart), '\0');
        DWORD read{};
        require(ReadFile(src, data.data(), DWORD(data.size()), &read, nullptr) && read == data.size());
        Document doc(data, cancel);
        doc.index();
        target = CreateFileW(out.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
                             nullptr);
        require(target != INVALID_HANDLE_VALUE);
        Revision revision{doc, target, {}};
        revision.write(data);
        if (!edits.empty()) {
            revision.write("\n");
            auto catalog = dictionary(doc.get(doc.root));
            require(!catalog.count("/Perms") && edits.rbegin()->first < count);
            revision.visit(catalog.at("/Pages"), {}, edits);
            require(revision.pages == count);
            revision.finish();
        }
        ok = !cancel && FlushFileBuffers(target);
    } catch (...) {
    }
    if (target != INVALID_HANDLE_VALUE) {
        if (!ok) {
            FILE_DISPOSITION_INFO remove{TRUE};
            SetFileInformationByHandle(target, FileDispositionInfo, &remove, sizeof(remove));
        }
        CloseHandle(target);
    }
    CloseHandle(src);
    return ok;
}
} // namespace lp
