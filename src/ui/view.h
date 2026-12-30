#pragma once
#include "../platform/player.h"
#include "../core/sizing.h"
#include "../platform/hdr.h"
#include <commctrl.h>
#include <deque>
#include "../platform/markup.h"

namespace lp {
struct Result {
    unsigned serial;
    int cell;
    std::unique_ptr<Content> data;
    std::shared_ptr<Task> task{};
};

class Loader {
    SRWLOCK lock = SRWLOCK_INIT;
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE thread{};
    std::deque<Request> queue;
    std::deque<Result> complete;
    unsigned active{};
    Request initial{};
    bool stop{}, resizeOffice{};
    static DWORD WINAPI work(void* context);

  public:
    bool start(Request first);
    void reset(unsigned serial);
    void resize();
    void submit(Request request);
    bool take(Result& result);
    ~Loader();
};

enum Command {
    Previous = 101,
    Next,
    Grid,
    Slides,
    Smaller,
    Larger,
    Fit,
    Rotate,
    Draw,
    Undo,
    Export,
    Share,
    Open,
    Full,
    Menu,
    BackPage,
    ForwardPage,
    Play,
    Mute,
    Trim,
    Revert,
    Motion,
    Pick,
    Copy,
    Cutout,
    Red,
    Blue,
    Yellow,
    White,
    RectangleTool,
    ArrowTool,
    Crop,
    OfficeMode,
    AsPng,
    Subject,
    Actual,
    FitWidth,
    AutomaticSize,
    FlatPdf,
    TextTool,
    SignatureTool,
    EllipseTool,
    ReadText,
    SelectMark,
    SaveSign,
    InsertSign,
    ForgetSign,
    Style,
    EditLabel,
    DeleteMark,
    DuplicateMark,
    Thicker,
    Thinner,
    PageStrip,
    FindInFile
};
enum Timer {
    Playback = 1,
    Slideshow,
    Animation,
    Sharpen,
    Waiting,
    SyncSelection,
    FindLater,
    HoverFrame,
    FirstShow,
    SeekPreview,
    TransitionEnd
};
constexpr int gridSize = 12;
struct Button {
    HWND window;
    Command id;
    Path hint;
    bool active;
    int width;
    RECT position{};
};
struct ViewWindow {
    Selection& selection;
    HWND window{}, owner{}, edit{}, video{}, tooltip{}, officeHost{};
    bool hasOffice{}, preferText{}, pickingSubject{};
    UINT dpi = 96;
    SavedSize preferred{};
    WindowExtent lastSize{};
    bool pdfProfile{}, sizeReady{}, sizeDirty{}, adjusting{}, inMove{};
    void watchSource();
    void detachSource();
    void syncSelection();
    void selectSize();
    Request fileRequest(HMONITOR display = nullptr) const;
    void createTextView();
    void observeSize();
    void applySize();
    void commitSize();
    void automaticSize();
    void setWidthMode(bool enabled);
    bool sourceDetail() const {
        return picture() && !imageEdited &&
               (kind() == Kind::svg || (kind() == Kind::image && content->reduced));
    }
    Extent displayExtent() const {
        if (sourceDetail()) return {content->width, content->height};
        return {content->bitmap->GetWidth(), content->bitmap->GetHeight()};
    }
    double fitScale() const;
    double zoomLimit() const { return sourceDetail() ? std::max(16., 1. / fitScale()) : 16.; }
    bool strip{}, flowJump{};
    int stripStart{}, flowPosition{};
    struct Mini {
        int page = -1;
        Bitmap image;
    };
    Mini mini[12];
    std::shared_ptr<Task> miniJob, neighborJob;
    Bitmap following;
    int pageWidth() const { return strip && kind() == Kind::pdf ? width() - px(122) : width(); }
    void pageExtras(HDC dc);
    void queueMini();
    void stripScroll(int step);
    void pageReset(bool reset);
    void positionPage(int offset);
    void alignPage();
    void scrollPage(int delta);
    bool dark{}, full{}, startFull{}, grid{}, slides{}, drawing{}, trimming{}, saving{}, live{}, pausedGif{};
    bool imageEdited{}, drag{}, hasVideo{}, holdFrame{}, opening{};
    unsigned pageCount{};
    std::shared_ptr<Task> textLayer, tile;
    bool reading{}, selecting{}, selectAll{}, autoRead{}, layerReady{}, tileReady{};
    POINT selectStart{};
    int firstWord = -1, lastWord = -1, linkDown = -1;
    HWND hoverBox{};
    int hoverX = -1;
    double hoverTime{}, scrubTime{};
    bool scrubQueued{}, resumeScrub{};
    UINT scrubDelay{};
    void scrub(double seconds);
    void endScrub(bool commit);
    bool waveTried{}, hoverQueued{};
    std::shared_ptr<Task> timelineJob;
    std::vector<BYTE> peaks;
    Bitmap hoverImage;
    void hover(POINT p);
    void displayHover();
    void timelineRequest();
    void endHover(bool reset = false);
    void timelineReady();
    HWND findEdit{};
    bool wasReading{}, findArrival{};
    int found = -1, findStep = 1;
    unsigned findRemaining{};
    std::shared_ptr<Task> findJob;
    void showFind();
    void closeFind();
    void layoutFind();
    void runFind(int step);
    void findMore(unsigned after);
    void foundPage();
    void startReading(bool ocr = false);
    void stopReading();
    void textReady();
    int wordAt(POINT p, bool nearest = false) const;
    int linkAt(POINT p) const;
    void readClick(POINT p);
    void readRelease(POINT p);
    void copySelection();
    void drawReading(Gdiplus::Graphics& g);
    void requestTile();
    bool needsTile() const;
    void scheduleTile();
    void resetTile();
    RECT body{}, timeline{}, oldRect{}, imageRect{};
    LONG_PTR oldStyle{};
    HFONT normal{}, bold{}, symbol{}, mono{}, heading{};
    HBRUSH paperBrush{};
    COLORREF background{}, paper{}, text{}, dim{}, accent{}, line{}, hot{};
    std::vector<Button> buttons;
    Loader loader;
    Player player;
    HWND hdrHost{};
    HMONITOR monitor{};
    bool canHdr{};
    HdrView hdr;
    void syncHdr();
    void imageBounds();
    unsigned serial{}, page{}, frame{};
    int pageBase{}, panX{}, panY{}, tracking{};
    double zoom = 1., textSize = 15.;
    POINT last{};
    std::unique_ptr<Content> content;
    std::unique_ptr<Content> thumbs[gridSize];
    PageEdits editedPages;
    Extent pdfInk{};
    Extent canvas() const {
        return content->directPdf ? pdfInk : Extent{content->bitmap->GetWidth(), content->bitmap->GetHeight()};
    }
    std::atomic_bool cancelPdf{};
    bool savingPdf{};
    std::vector<Transform> transforms;
    std::vector<Stroke> strokes;
    bool editingMarks{}, resizingMark{}, movingMark{};
    int selectedMark = -1, captionMark = -1;
    Stroke beforeMove{};
    struct MarkChange {
        enum Action { modify, remove, add } action;
        int index;
        Stroke before;
    };
    std::vector<MarkChange> changes;
    void rememberChange(MarkChange::Action action, int index);
    void editMark(Command cmd);
    void markClick(POINT p);
    void markMove(POINT p);
    void markRelease();
    void drawSelection(Gdiplus::Graphics& graphics);
    bool selected() const { return selectedMark >= 0 && size_t(selectedMark) < strokes.size(); }
    HWND caption{};
    Gdiplus::PointF captionOrigin{};
    float captionSize{};
    void startText(POINT p);
    void endText(bool accept);
    Tool tool = Tool::pen;
    Gdiplus::ARGB ink = 0xffed404e;
    Range range;
    Path note;
    bool error{};
    explicit ViewWindow(Selection& source) : selection(source) {}
    ~ViewWindow();
    int px(int n) const { return MulDiv(n, int(dpi), 96); }
    int width() const { return body.right; }
    int height() const { return body.bottom - body.top; }
    int count() const { return int(selection.files.size()); }
    const Path& path() const { return selection.files[selection.index]; }
    Kind kind() const { return content ? content->kind : Kind::info; }
    bool media() const { return kind() == Kind::media || live; }
    bool picture() const { return content && content->bitmap && !media(); }
    bool animated() const { return picture() && !content->delays.empty(); }
    double duration() const;
    double time() const;
    void seek(double t);
    HWND proxy{};
    ComPtr<IUnknown> transition, transitionTarget;
    bool closingView{}, pendingFade{};
    ULONGLONG lastChange{};
    static bool motionEnabled();
    bool prepareTransition(bool closing = false, bool changing = false);
    void startTransition(bool changing = false);
    void finishTransition();
    void present();
    void init();
    void fonts();
    void theme();
    void layout();
    void controls(bool headerOnly = false);
    void button(Command id, const wchar_t* icon, const wchar_t* tip, bool active = false, int size = 34);
    void arrange(size_t start, int x, int y);
    void drawButton(DRAWITEMSTRUCT& item);
    void paint(HDC dc, RECT dirty);
    void paintImage(Gdiplus::Graphics& graphics);
    void rememberPage();
    void drawGrid(HDC dc);
    int columns() const {
        int items = std::min(gridSize, count() - pageBase);
        return items <= 2 ? items : items <= 4 ? 2 : items <= 6 ? 3 : 4;
    }
    RECT cellRect(int n) const;
    void setFull(bool enable);
    void refresh(bool reset = true);
    void loaded();
    void playEvent(LPARAM event);
    void stopSlide();
    void change(int step);
    void filePage(int step);
    void command(Command cmd);
    void menu(const POINT* screen = nullptr);
    void save(bool asPng = false, bool flatten = false);
    Bitmap subjectAt(const POINT* point);
    void copy(bool subject, const POINT* point = nullptr);
    bool originalPixels();
    Bitmap flattened();
    void click(POINT point);
    void move(POINT point);
    void finishDrag();
    void zoomAt(double step, POINT point);
    bool keyboard(MSG& msg);
    LRESULT handle(UINT msg, WPARAM w, LPARAM l);
    static LRESULT CALLBACK proc(HWND window, UINT msg, WPARAM w, LPARAM l);
};
} // namespace lp
