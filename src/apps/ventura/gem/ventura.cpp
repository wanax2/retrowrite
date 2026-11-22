// ventura.cpp - Ventura Publisher 2.0 (Ventura Software / Xerox, 1988), as it looked under GEM:
// the menu bar, the title bar, the side-bar with the four mode icons (Frame, Paragraph, Text,
// Graphic), the addition button, the assignment list and the current selection box, the rulers,
// and the page itself, set in real type.
//
//   Frame mode (Ctrl+U)      select, move and size frames; Add New Frame and drag one out;
//                            a file in the list goes into the selected frame; Del removes it
//   Paragraph mode (Ctrl+I)  click a paragraph, click a tag to apply it (F2-F10 too); the
//                            Paragraph menu sets the tag's font, alignment, spacing, rules, breaks
//   Text mode (Ctrl+O)       edit the text in place: type, Backspace, Del, Enter, arrows, select
//                            with Shift or the mouse; Bold / Italic / Underline / Normal in the list
//   Graphic mode (Ctrl+P)    lines, boxes and circles drawn on the page
//
// Views: Reduced (Ctrl+R), Normal (Ctrl+N), Enlarged (Ctrl+E), Facing Pages; PgUp / PgDn turn
// pages, Ctrl+G goes to one, Ctrl+W hides the side-bar. Files: the chapter (.CHP), its style sheet
// (.STY), Ventura text files (.TXT with @TAG = and <B> codes); Load Text/Picture also takes any
// document RetroWrite reads (WordPerfect, Word, WordStar, RTF, DOCX ...) and BMP / PNG / JPEG / GIF
// pictures. To Print sends the pages to a Windows printer (or Print to PDF).
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <map>
#include "app.h"
#include "canvas_gdi.h"
#include "doc.h"
#include "fileio.h"
#include "gem.h"
#include "util.h"
#include "vp.h"
#ifdef RW_LINUX
bool rwLoadPicture(const wchar_t* path, int& w, int& h, std::vector<uint32_t>& px);  // linux/picture_linux.cpp
#endif

using vp::Article;
using vp::Chapter;
using vp::FontKey;
using vp::Frame;
using vp::Graphic;
using vp::Line;
using vp::MeasureCache;
using vp::Metrics;
using vp::PageLayout;
using vp::Piece;
using vp::Rule;
using vp::Run;
using vp::StyleSheet;
using vp::Tag;
using vp::VA_CENTER;
using vp::VA_JUSTIFY;
using vp::VA_LEFT;
using vp::VA_RIGHT;
using vp::baseName;
using vp::columnsOf;
using vp::dirOf;
using vp::offsetAt;
using vp::readFile;
using vp::writeFile;
using vp::xOf;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string S8(const std::u32string& s) { return toUtf8(s); }
std::wstring WS(const std::string& s) { return utf8ToW(s); }
std::string NS(const std::wstring& s) { return wToUtf8(s); }
std::string fmt(double v, int dec = 2) {
    char b[32];
    snprintf(b, sizeof b, "%.*f", dec, v);
    std::string s = b;
    if (s.find('.') != std::string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s;
}
std::string upperA(std::string s) {
    for (auto& c : s) c = (char)toupper((unsigned char)c);
    return s;
}

// ------------------------------------------------------------------ the type faces
const wchar_t* windowsFace(const std::string& f) {
    std::string u = upperA(f);
    if (u == "DUTCH" || u == "TIMES" || u == "TIMES ROMAN") return L"Times New Roman";
    if (u == "SWISS" || u == "HELVETICA" || u == "HELV") return L"Arial";
    if (u == "COURIER") return L"Courier New";
    if (u == "SYMBOL") return L"Symbol";
    return nullptr;
}

// widths in points from the canvas's fonts, measured at a large size for precision
class CanvasMetrics : public Metrics {
public:
    Canvas* c = nullptr;
    std::map<FontKey, int> fonts;
    std::map<std::string, std::wstring> faces;
    static constexpr double REF = 48;
    int font(const FontKey& f) {
        auto it = fonts.find(f);
        if (it != fonts.end()) return it->second;
        std::wstring face = windowsFace(f.face) ? windowsFace(f.face) : WS(f.face);
        int id = c->createFont(face.c_str(), REF, f.bold, f.italic, false);
        fonts[f] = id;
        return id;
    }
    double pxPerPt() const { return c->scale * 96.0 / 72.0; }
    double width(const FontKey& f, const std::u32string& s) override {
        return c->textWidth(s, font(f)) / pxPerPt() * (f.size / REF);
    }
    double ascent(const FontKey& f) override { return c->fontAscent(font(f)) / pxPerPt() * (f.size / REF); }
};

// ------------------------------------------------------------------ pictures
struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
    bool ok = false;
};
bool loadPicture(const std::wstring& path, Picture& out) {
#ifdef RW_LINUX  // no Windows Imaging Component: linux/picture_linux.cpp decodes PNG, JPEG, BMP and GIF
    out = Picture();
    out.ok = rwLoadPicture(path.c_str(), out.w, out.h, out.px);
    return out.ok;
#else
    out = Picture();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* fac = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&fac)) || !fac)
        return false;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    bool ok = false;
    if (SUCCEEDED(fac->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(fac->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        UINT w = 0, h = 0;
        conv->GetSize(&w, &h);
        if (w > 0 && h > 0 && (unsigned long long)w * h < 40000000ull) {
            std::vector<uint8_t> buf((size_t)w * h * 4);
            if (SUCCEEDED(conv->CopyPixels(nullptr, w * 4, (UINT)buf.size(), buf.data()))) {
                out.w = (int)w;
                out.h = (int)h;
                out.px.resize((size_t)w * h);
                for (size_t i = 0; i < out.px.size(); ++i) {
                    unsigned b = buf[i * 4], g = buf[i * 4 + 1], r = buf[i * 4 + 2], a = buf[i * 4 + 3];
                    // over white paper
                    r = (r * a + 255 * (255 - a)) / 255;
                    g = (g * a + 255 * (255 - a)) / 255;
                    b = (b * a + 255 * (255 - a)) / 255;
                    out.px[i] = (r << 16) | (g << 8) | b;
                }
                out.ok = ok = true;
            }
        }
    }
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (dec) dec->Release();
    fac->Release();
    return ok;
#endif
}
// a 24-bit BMP of the sample's picture: hills under a sun, drawn here
bool writeSampleBmp(const std::wstring& path) {
    const int W = 320, H = 200;
    std::vector<uint8_t> px((size_t)W * H * 3);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            double r, g, b;
            // sky: light at the horizon
            double t = y / (double)H;
            r = 90 + 140 * t, g = 140 + 100 * t, b = 230;
            double dx = x - 230, dy = y - 60;
            if (dx * dx + dy * dy < 30 * 30) r = 255, g = 220, b = 80;   // the sun
            double hill1 = 140 + 25 * std::sin(x / 40.0), hill2 = 165 + 18 * std::sin(x / 23.0 + 1.3);
            if (y > hill1) r = 70, g = 140, b = 70;
            if (y > hill2) r = 40, g = 105, b = 45;
            size_t i = ((size_t)(H - 1 - y) * W + x) * 3;   // bottom-up
            px[i] = (uint8_t)b;
            px[i + 1] = (uint8_t)g;
            px[i + 2] = (uint8_t)r;
        }
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    ih.biSize = sizeof ih;
    ih.biWidth = W;
    ih.biHeight = H;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    ih.biSizeImage = (DWORD)px.size();
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + (DWORD)px.size();
    std::string data((const char*)&fh, sizeof fh);
    data.append((const char*)&ih, sizeof ih);
    data.append((const char*)px.data(), px.size());
    return writeFile(NS(path), data);
}

// ------------------------------------------------------------------ the sample chapter
std::wstring vpDir() {
    wchar_t buf[MAX_PATH];
    std::wstring d;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) d = std::wstring(buf) + L"\\RetroWrite";
    CreateDirectoryW(d.c_str(), nullptr);
    d += L"\\Ventura";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}
const char* kSampleMain =
    "@HEADLINE = The RetroWrite Gazette\r\n\r\n"
    "@BYLINE = A newsletter set in Ventura Publisher - in this program\r\n\r\n"
    "This page is a chapter: a list of text files and pictures placed into frames, laid out by the "
    "rules of a style sheet. The text you are reading is one text file, NEWSLTR.TXT, flowing down "
    "the two columns of the base page and on to the next page when the first one is full.\r\n\r\n"
    "Every paragraph carries a <B>tag<D>. The tag says what the paragraph looks like: its type face "
    "and size, how it is aligned, the space above and below it, rules above or below, and whether it "
    "starts a new page. Change a tag and every paragraph that carries it changes with it. That is "
    "the idea that made Ventura the tool for long documents.\r\n\r\n"
    "@SUBHEAD = Four ways to work\r\n\r\n"
    "The four icons at the top of the side-bar are the four modes. In <I>Frame<D> mode you place and "
    "size frames, and load text or pictures into them. In <I>Paragraph<D> mode you click a paragraph "
    "and then click a tag in the list. In <I>Text<D> mode you edit the words themselves. In "
    "<I>Graphic<D> mode you draw lines, boxes and circles.\r\n\r\n"
    "@QUOTE = Change the tag, and every paragraph that wears it follows.\r\n\r\n"
    "@SUBHEAD = Text that flows around\r\n\r\n"
    "The picture at the top of this page sits in a frame of its own. The body text flows around it: "
    "move the frame in Frame mode and watch the columns make room for it. The box with the border "
    "is another frame, holding a second text file, SIDEBAR.TXT.\r\n\r\n"
    "@BULLET = Frames hold text or pictures.\r\n\r\n"
    "@BULLET = Tags hold the formatting.\r\n\r\n"
    "@BULLET = The chapter holds them all together.\r\n\r\n"
    "@SUBHEAD = The files\r\n\r\n"
    "Text files keep Ventura's own codes: a paragraph's tag at its start, like @SUBHEAD =, and "
    "codes such as <<B> for <B>bold<D> and <<I> for <I>italic<D>. Any word processor can edit them, "
    "and Ventura reads the changes back the next time the chapter opens.\r\n\r\n"
    "@SUBHEAD = Printing\r\n\r\n"
    "To Print in the File menu sends the pages to a Windows printer. Choose Microsoft Print to PDF "
    "and the newsletter becomes a PDF file, set exactly as it looks here.\r\n\r\n"
    "@SUBHEAD = Page two\r\n\r\n"
    "Long documents were Ventura's strength: manuals, books and reports of hundreds of pages, each "
    "chapter a file, each chapter flowing through as many pages as it needs. Add text to this file "
    "and the pages follow.\r\n\r\n"
    "The footer at the bottom of each page comes from the Chapter menu's Headers & Footers; [P#] "
    "there becomes the page number.\r\n";
const char* kSampleSide =
    "@SIDEBAR = <B>In this issue<D>\r\n\r\n"
    "@SIDEBAR = Tags and style sheets\r\n\r\n"
    "@SIDEBAR = Frames and runaround\r\n\r\n"
    "@SIDEBAR = Printing to PDF\r\n";

void makeSample() {
    std::wstring d = vpDir();
    std::wstring chp = d + L"\\SAMPLE.CHP";
    if (GetFileAttributesW(chp.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    writeFile(NS(d + L"\\NEWSLTR.TXT"), kSampleMain);
    writeFile(NS(d + L"\\SIDEBAR.TXT"), kSampleSide);
    writeSampleBmp(d + L"\\SCENE.BMP");
    StyleSheet s = StyleSheet::defaults();
    s.name = "SAMPLE";
    s.columns = 2;
    s.gutter = 18;
    s.marginT = 54;
    writeFile(NS(d + L"\\SAMPLE.STY"), writeStyle(s));
    Chapter c;
    c.path = NS(chp);
    c.styPath = NS(d + L"\\SAMPLE.STY");
    c.main = "NEWSLTR.TXT";
    c.addArticle("NEWSLTR.TXT", NS(d + L"\\NEWSLTR.TXT"));
    c.addArticle("SIDEBAR.TXT", NS(d + L"\\SIDEBAR.TXT"));
    Frame pic;
    pic.page = 0;
    pic.x = 333;
    pic.y = 160;
    pic.w = 207;
    pic.h = 130;
    pic.picture = NS(d + L"\\SCENE.BMP");
    pic.border = true;
    c.frames.push_back(pic);
    Frame side;
    side.page = 0;
    side.x = 72;
    side.y = 560;
    side.w = 150;
    side.h = 120;
    side.article = "SIDEBAR.TXT";
    side.border = true;
    c.frames.push_back(side);
    Graphic g;
    g.kind = Graphic::LINE;
    g.x1 = 72;
    g.x2 = 540;
    g.y1 = g.y2 = 735;
    g.width = 0.5;
    c.graphics.push_back(g);
    c.footers = true;
    c.footer[2] = "Page [P#]";
    c.footer[0] = "The RetroWrite Gazette";
    writeFile(NS(chp), writeChapter(c));
}

// ------------------------------------------------------------------ what stays between look changes
enum Mode { M_FRAME, M_PARA, M_TEXT, M_GRAPHIC };
enum View { V_REDUCED, V_NORMAL, V_ENLARGED, V_FACING };
struct Caret {
    int art = -1, para = 0, off = 0;
};
struct VState {
    Chapter ch;
    bool loaded = false;
    bool fromGem = false;       // started from the GEM Desktop: Quit goes back there
    int mode = M_TEXT, view = V_NORMAL;
    bool sidebar = true, rulers = true, pictures = true, guides = true;
    int page = 0;
    int sx = 0, sy = 0;           // scroll, device pixels
    int frame = -1;               // selected frame (-1 none, -2 the base page)
    int graphic = -1;
    Caret caret, anchor;          // text selection: anchor..caret
    int tool = 0;                 // graphic mode: 0 select, 1 line, 2 box, 3 circle
    std::vector<Chapter> undo;
    std::wstring lastDir;
};
VState& ST() {
    static VState s;
    return s;
}
std::wstring gPendingChapter;   // a chapter the GEM Desktop asked to open

enum Cmd {
    C_ABOUT = 1, C_LOOK, C_KEYS,
    C_NEW, C_OPEN, C_SAVE, C_SAVEAS, C_ABANDON, C_LOAD, C_LOADSTY, C_SAVESTY, C_PRINT, C_EXPORT, C_QUIT,
    C_UNDO, C_CUT, C_COPY, C_PASTE, C_SELALL,
    C_FACING, C_REDUCED, C_NORMAL, C_ENLARGED, C_MFRAME, C_MPARA, C_MTEXT, C_MGRAPHIC,
    C_PAGESIZE, C_HEADERS, C_GOTO, C_INSPAGE,
    C_SIZING, C_MARGINS, C_RULEBOX, C_ADDFRAME, C_REMOVETEXT,
    C_FONT, C_ALIGN, C_SPACING, C_BREAKS, C_RULES, C_TAGLIST,
    C_LINEATTR, C_FILLATTR,
    C_SIDEBAR, C_RULERS, C_PICTURES, C_GUIDES,
};

class VenturaTheme : public Theme {
public:
    explicit VenturaTheme(App& a) : A(a), V(ST()) {
        if (!V.loaded) {
            makeSample();
            std::string err;
            if (!openChapter(NS(vpDir() + L"\\SAMPLE.CHP"), err)) newChapter();
            V.lastDir = vpDir();
        }
        V.mode = A.opt("vp.mode", M_TEXT);
        V.view = A.opt("vp.view", V_NORMAL);
        V.sidebar = A.opt("vp.sidebar", 1) != 0;
        buildMenus();
        if (gPendingChapter.empty()) V.fromGem = false;
        else {
            std::string p = NS(gPendingChapter), err;
            gPendingChapter.clear();
            if (anyDirty()) note = U"Save or abandon this chapter first (File menu) to open " + U8(baseName(p)) + U".";
            else if (!openChapter(p, err)) note = U8(err);
            else V.lastDir = WS(dirOf(p));
        }
    }
    const wchar_t* name() const override { return L"Ventura Publisher"; }
    bool idle() const override { return !dlg && !mb.active(); }
    bool requestClose() override {
        askSave([this] { A.quit(); });
        return false;
    }

private:
    App& A;
    VState& V;
    gem::MenuBar mb;
    std::unique_ptr<gem::Dialog> dlg;
    CanvasMetrics cm;
    std::unique_ptr<MeasureCache> mc;
    double mcScale = 0;
    vp::Layout L;
    bool dirtyLayout = true;
    std::map<std::string, Picture> pics;
    std::u32string note;          // a message under the side-bar
    // the screen, from the last paint
    int W = 0, H = 0, cw = 8, chh = 16, p = 1;
    int mbH = 0, titleY = 0, titleH = 0, sideW = 0, workX = 0, workY = 0, workW = 0, workH = 0, rulerW = 0;
    double k = 1;                 // device pixels per point in this view
    int pageX[2] = {0, 0}, pageY = 0, pagesShown = 1, firstShown = 0;
    struct Hit {
        int x, y, w, h, what, arg;
    };
    std::vector<Hit> hits;        // side-bar buttons and list rows
    enum { H_MODE, H_ADD, H_LIST, H_LISTUP, H_LISTDN };
    int listTop = 0;
    // mouse
    bool down = false;
    int dragKind = 0;             // 0 none, 1 move frame, 2 size frame (handle in dragHandle), 3 new frame, 4 text select, 5 new graphic, 6 move graphic, 7 scroll thumb
    int dragHandle = 0;
    double dragX0 = 0, dragY0 = 0;   // points
    Frame dragFrame0;
    Graphic dragG0;
    bool adding = false;          // Add New Frame armed
    double newX0 = 0, newY0 = 0, newX1 = 0, newY1 = 0;

    // ---------------------------------------------------------------- menus
    void buildMenus() {
        using gem::Menu;
        using gem::MenuItem;
        auto it = [](const char32_t* l, int id, const char32_t* key = U"") {
            MenuItem m;
            m.label = l;
            m.id = id;
            m.key = key;
            return m;
        };
        MenuItem sep;
        sep.sep = true;
        mb.menus = {
            {U"Desk", {it(U"Publisher Info...", C_ABOUT), it(U"Keys...", C_KEYS), sep, it(U"Change Look...", C_LOOK)}},
            {U"File", {it(U"New", C_NEW), it(U"Open Chapter...", C_OPEN), it(U"Save", C_SAVE, U"^S"), it(U"Save As...", C_SAVEAS),
                       it(U"Abandon...", C_ABANDON), sep, it(U"Load Text/Picture...", C_LOAD, U"^L"), it(U"Load Diff. Style...", C_LOADSTY),
                       it(U"Save As New Style...", C_SAVESTY), sep, it(U"To Print...", C_PRINT), it(U"Save Page as Picture...", C_EXPORT), sep,
                       it(U"Quit", C_QUIT)}},
            {U"Edit", {it(U"Undo", C_UNDO, U"^Z"), sep, it(U"Cut", C_CUT, U"Del"), it(U"Copy", C_COPY, U"⇧Del"),
                       it(U"Paste", C_PASTE, U"Ins"), sep, it(U"Select All", C_SELALL)}},
            {U"View", {it(U"Facing Pages View", C_FACING), it(U"Reduced View", C_REDUCED, U"^R"), it(U"Normal View (1x)", C_NORMAL, U"^N"),
                       it(U"Enlarged View (2x)", C_ENLARGED, U"^E"), sep, it(U"Frame Setting", C_MFRAME, U"^U"),
                       it(U"Paragraph Tagging", C_MPARA, U"^I"), it(U"Text Editing", C_MTEXT, U"^O"), it(U"Graphic Drawing", C_MGRAPHIC, U"^P")}},
            {U"Chapter", {it(U"Page Size & Layout...", C_PAGESIZE), it(U"Headers & Footers...", C_HEADERS), sep,
                          it(U"Go to Page...", C_GOTO, U"^G"), it(U"Insert Page", C_INSPAGE)}},
            {U"Frame", {it(U"Sizing & Scaling...", C_SIZING), it(U"Margins & Columns...", C_MARGINS), it(U"Ruling Box Around", C_RULEBOX),
                        sep, it(U"Add New Frame", C_ADDFRAME), it(U"Remove Text/File", C_REMOVETEXT)}},
            {U"Paragraph", {it(U"Font...", C_FONT), it(U"Alignment...", C_ALIGN), it(U"Spacing...", C_SPACING), it(U"Breaks...", C_BREAKS),
                            it(U"Ruling Lines...", C_RULES), sep, it(U"Update Tag List...", C_TAGLIST)}},
            {U"Graphic", {it(U"Line Attributes...", C_LINEATTR), it(U"Fill Attributes...", C_FILLATTR)}},
            {U"Options", {it(U"Hide Side-Bar", C_SIDEBAR, U"^W"), it(U"Hide Rulers", C_RULERS), it(U"Hide Pictures", C_PICTURES),
                          it(U"Hide Column Guides", C_GUIDES)}},
        };
        mb.onOpen = [this](int m) {
            for (auto& mm : mb.menus)
                for (auto& i : mm.items) {
                    switch (i.id) {
                        case C_FACING: i.checked = V.view == V_FACING; break;
                        case C_REDUCED: i.checked = V.view == V_REDUCED; break;
                        case C_NORMAL: i.checked = V.view == V_NORMAL; break;
                        case C_ENLARGED: i.checked = V.view == V_ENLARGED; break;
                        case C_MFRAME: i.checked = V.mode == M_FRAME; break;
                        case C_MPARA: i.checked = V.mode == M_PARA; break;
                        case C_MTEXT: i.checked = V.mode == M_TEXT; break;
                        case C_MGRAPHIC: i.checked = V.mode == M_GRAPHIC; break;
                        case C_SIDEBAR: i.label = V.sidebar ? U"Hide Side-Bar" : U"Show Side-Bar"; break;
                        case C_RULERS: i.label = V.rulers ? U"Hide Rulers" : U"Show Rulers"; break;
                        case C_PICTURES: i.label = V.pictures ? U"Hide Pictures" : U"Show Pictures"; break;
                        case C_GUIDES: i.label = V.guides ? U"Hide Column Guides" : U"Show Column Guides"; break;
                        case C_RULEBOX: i.checked = V.frame >= 0 && V.ch.frames[V.frame].border; i.disabled = V.frame < 0; break;
                        case C_SIZING: case C_REMOVETEXT: i.disabled = V.frame < 0; break;
                        case C_FONT: case C_ALIGN: case C_SPACING: case C_BREAKS: case C_RULES: i.disabled = curTagIndex() < 0; break;
                        case C_LINEATTR: case C_FILLATTR: i.disabled = V.graphic < 0; break;
                        case C_UNDO: i.disabled = V.undo.empty(); break;
                    }
                }
            (void)m;
        };
    }

    // ---------------------------------------------------------------- the chapter
    void newChapter() {
        Chapter c;
        c.sty = StyleSheet::defaults();
        c.styPath = NS(vpDir() + L"\\UNTITLED.STY");
        c.path = NS(vpDir() + L"\\UNTITLED.CHP");
        Article& a = c.addArticle("UNTITLED.TXT", NS(vpDir() + L"\\UNTITLED.TXT"));
        a.paras.push_back(vp::Para());
        a.dirty = true;
        c.main = "UNTITLED.TXT";
        c.dirty = false;
        V.ch = c;
        resetView();
        V.loaded = true;
    }
    void resetView() {
        V.page = 0;
        V.sx = V.sy = 0;
        V.frame = V.graphic = -1;
        V.caret = V.anchor = Caret();
        int mi = V.ch.articleIndex(V.ch.main);
        if (mi >= 0) V.caret.art = V.anchor.art = mi;
        V.undo.clear();
        pics.clear();
        changed(false);
    }
    bool openChapter(const std::string& path, std::string& err) {
        std::string text;
        if (!readFile(path, text)) {
            err = "Can't read " + path;
            return false;
        }
        Chapter c;
        c.path = path;
        if (!parseChapter(text, dirOf(path), c, err)) return false;
        std::string st;
        if (c.styPath.empty() || !readFile(c.styPath, st) || !parseStyle(st, c.sty, err)) {
            c.sty = StyleSheet::defaults();
            if (c.styPath.empty()) c.styPath = dirOf(path) + "\\" + baseName(path).substr(0, baseName(path).find('.')) + ".STY";
        }
        for (auto& a : c.articles) {
            std::string e;
            if (!loadArticle(a, a.path, e)) a.paras = {vp::Para()};
        }
        V.ch = c;
        V.loaded = true;
        resetView();
        return true;
    }
    bool saveChapter(std::string& err) {
        Chapter& c = V.ch;
        std::string dir = dirOf(c.path);
        for (auto& a : c.articles) {
            if (a.path.empty()) a.path = dir + "\\" + a.name;
            if (!a.dirty && readFileExists(a.path)) continue;
            if (!saveArticle(a, a.path, err)) return false;
            a.dirty = false;
        }
        if (!writeFile(c.styPath, writeStyle(c.sty))) {
            err = "Can't write " + c.styPath;
            return false;
        }
        if (!writeFile(c.path, writeChapter(c))) {
            err = "Can't write " + c.path;
            return false;
        }
        c.dirty = false;
        return true;
    }
    static bool readFileExists(const std::string& p) { return GetFileAttributesW(WS(p).c_str()) != INVALID_FILE_ATTRIBUTES; }
    bool anyDirty() const {
        if (V.ch.dirty) return true;
        for (auto& a : V.ch.articles)
            if (a.dirty) return true;
        return false;
    }
    void askSave(std::function<void()> then) {
        if (!anyDirty()) {
            then();
            return;
        }
        show(gem::alert(2, U"Save the changes to\n" + U8(baseName(V.ch.path)) + U" first?", {U"Save", U"Don't Save", U"Cancel"},
                         [this, then](int b) {
                             if (b == 0) {
                                 std::string err;
                                 if (!saveChapter(err)) {
                                     message(3, U8(err));
                                     return;
                                 }
                                 then();
                             } else if (b == 1) then();
                         }));
    }
    void message(int icon, const std::u32string& t) { show(gem::alert(icon, t, {U"OK"}, nullptr)); }
    // dialogs open through here: a dialog's own callback may open the next one
    std::unique_ptr<gem::Dialog> pending;
    void show(std::unique_ptr<gem::Dialog> d) {
        if (d && d->focus < 0) d->focusFirst();
        pending = std::move(d);
    }
    void settle() {
        if (dlg && dlg->done) dlg.reset();
        if (pending) {
            dlg = std::move(pending);
            if (dlg->focus < 0) dlg->focusFirst();
        }
    }
    void snapshot() {
        V.undo.push_back(V.ch);
        if (V.undo.size() > 40) V.undo.erase(V.undo.begin());
    }
    void changed(bool doc = true) {
        dirtyLayout = true;
        if (doc) V.ch.dirty = true;
    }
    void touch(int art) {
        if (art >= 0 && art < (int)V.ch.articles.size()) V.ch.articles[art].dirty = true;
        changed(false);
    }
    int curTagIndex() {
        if (V.caret.art < 0 || V.caret.art >= (int)V.ch.articles.size()) return -1;
        const Article& a = V.ch.articles[V.caret.art];
        if (V.caret.para < 0 || V.caret.para >= (int)a.paras.size()) return -1;
        return V.ch.sty.find(a.paras[V.caret.para].tag) >= 0 ? V.ch.sty.find(a.paras[V.caret.para].tag) : V.ch.sty.find("Body Text");
    }
    vp::Para* curPara() {
        if (V.caret.art < 0 || V.caret.art >= (int)V.ch.articles.size()) return nullptr;
        Article& a = V.ch.articles[V.caret.art];
        if (V.caret.para < 0 || V.caret.para >= (int)a.paras.size()) return nullptr;
        return &a.paras[V.caret.para];
    }
    int pageCount() const { return std::max(1, (int)L.pages.size()); }

    // ---------------------------------------------------------------- layout
    void ensureLayout(Canvas& c) {
        cm.c = &c;
        if (!mc || mcScale != c.scale) {
            mc = std::make_unique<MeasureCache>(cm);
            cm.fonts.clear();
            mcScale = c.scale;
            dirtyLayout = true;
        }
        if (dirtyLayout) {
            L = layout(V.ch, *mc);
            dirtyLayout = false;
            V.page = std::clamp(V.page, 0, pageCount() - 1);
        }
    }
    Picture& picture(const std::string& path) {
        auto it = pics.find(path);
        if (it != pics.end()) return it->second;
        Picture& pc = pics[path];
        loadPicture(WS(path), pc);
        return pc;
    }

    // ---------------------------------------------------------------- painting
    int drawFont(Canvas& c, const FontKey& f, double kk, bool underline = false) {
        std::wstring face = windowsFace(f.face) ? windowsFace(f.face) : WS(f.face);
        double pts = f.size * kk * 72.0 / (96.0 * c.scale);
        pts = std::round(pts * 4) / 4;   // fewer distinct fonts
        return c.createFont(face.c_str(), std::max(1.0, pts), f.bold, f.italic, underline);
    }
    double viewK(Canvas& c, int areaW, int areaH) {
        double base = c.scale * 96.0 / 72.0;
        const StyleSheet& s = V.ch.sty;
        switch (V.view) {
            case V_REDUCED: return std::max(0.2, std::min((areaH - 20.0 * p) / s.pageH, (areaW - 20.0 * p) / s.pageW));
            case V_ENLARGED: return base * 2;
            case V_FACING: return std::max(0.15, std::min((areaH - 20.0 * p) / s.pageH, (areaW - 30.0 * p) / (2 * s.pageW)));
            default: return base;
        }
    }

public:
    void paint(Canvas& c) override {
        W = c.w;
        H = c.h;
        p = gem::px(c);
        cw = gem::cw(c);
        chh = gem::ch(c);
        settle();
        ensureLayout(c);
        if (follow) followCaret();
        hits.clear();
        c.fill(0, 0, W, H, gem::WHITE);
        mbH = mb.height(c);
        mb.draw(c, 0, W);
        // the window's title bar
        titleY = mbH;
        titleH = chh + 4 * p;
        gem::dither(c, 0, titleY, W, titleH, gem::WHITE, gem::BLACK);
        c.fill(0, titleY + titleH - p, W, p, gem::BLACK);
        c.fill(0, titleY, cw * 2 + 2 * p, titleH - p, gem::WHITE);
        c.frame(0, titleY, cw * 2 + 2 * p, titleH, gem::BLACK, p);
        gem::text(c, p + cw / 2, titleY + 2 * p, U"■", gem::BLACK);   // close box
        c.fill(W - cw * 2 - 2 * p, titleY, cw * 2 + 2 * p, titleH - p, gem::WHITE);
        c.frame(W - cw * 2 - 2 * p, titleY, cw * 2 + 2 * p, titleH, gem::BLACK, p);
        gem::text(c, W - cw * 2 + cw / 2 - p, titleY + 2 * p, U"◆", gem::BLACK);   // full box
        std::u32string title = U" VENTURA PUBLISHER — " + U8(upperA(baseName(V.ch.path))) + (anyDirty() ? U" *" : U"") + U" ";
        int tw = gem::textW(c, title);
        int tx = (W - tw) / 2;
        c.fill(tx, titleY + p, tw, titleH - 3 * p, gem::WHITE);
        gem::text(c, tx, titleY + 2 * p, title, gem::BLACK);
        int top = titleY + titleH;
        // the side-bar
        sideW = V.sidebar ? 22 * cw : 0;
        if (V.sidebar) drawSidebar(c, top);
        // the work area: rulers, scroll bars, the pasteboard and the page
        workX = sideW;
        workY = top;
        workW = W - sideW;
        workH = H - top;
        rulerW = V.rulers ? 3 * cw : 0;
        int rulerH = V.rulers ? chh : 0;
        int sbw = cw + 2 * p, sbh = chh;
        int ax = workX + rulerW, ay = workY + rulerH, aw = workW - rulerW - sbw, ah = workH - rulerH - sbh;
        c.fill(ax, ay, aw, ah, gem::GRAY);
        k = viewK(c, aw, ah);
        const StyleSheet& s = V.ch.sty;
        int pw = (int)std::lround(s.pageW * k), ph = (int)std::lround(s.pageH * k);
        pagesShown = V.view == V_FACING ? 2 : 1;
        int totalW = pagesShown * pw + (pagesShown + 1) * 10 * p, totalH = ph + 20 * p;
        V.sx = std::clamp(V.sx, 0, std::max(0, totalW - aw));
        V.sy = std::clamp(V.sy, 0, std::max(0, totalH - ah));
        int x0 = totalW <= aw ? ax + (aw - totalW) / 2 + 10 * p : ax + 10 * p - V.sx;
        pageY = totalH <= ah ? ay + (ah - totalH) / 2 + 10 * p : ay + 10 * p - V.sy;
        if (V.view == V_FACING) {
            // right-hand pages are odd-numbered: page 1 stands alone on the right
            int n = V.page + 1;
            firstShown = n % 2 == 0 ? V.page : V.page - 1;
            pageX[0] = x0;
            pageX[1] = x0 + pw + 10 * p;
        } else {
            firstShown = V.page;
            pageX[0] = x0;
        }
        c.clip(ax, ay, aw, ah);
        for (int i = 0; i < pagesShown; ++i) {
            int pg = firstShown + i;
            if (pg < 0 || pg >= pageCount()) continue;
            drawPage(c, pg, pageX[i], pageY, k, false);
        }
        c.unclip();
        if (V.rulers) drawRulers(c, ax, ay, aw, ah);
        drawScrollbars(c, ax, ay, aw, ah, sbw, sbh, totalW, totalH);
        mb.drawDrop(c);
        if (dlg) dlg->draw(c);
    }

private:
    int areaX() const { return workX + rulerW; }
    int areaY() const { return workY + (V.rulers ? chh : 0); }
    int areaW() const { return workW - rulerW - (cw + 2 * p); }
    int areaH() const { return workH - (V.rulers ? chh : 0) - chh; }

    void drawSidebar(Canvas& c, int top) {
        int w = sideW, y = top + chh / 2;
        c.fill(w - p, top, p, H - top, gem::BLACK);
        // the four mode icons
        int bw = (w - 2 * cw) / 4, bh = 2 * chh + 4 * p;
        for (int i = 0; i < 4; ++i) {
            int bx = cw + i * bw, by = y;
            bool on = V.mode == i;
            c.fill(bx, by, bw - p, bh, on ? gem::BLACK : gem::WHITE);
            c.frame(bx, by, bw - p, bh, gem::BLACK, p);
            drawModeIcon(c, i, bx, by, bw - p, bh, on ? gem::WHITE : gem::BLACK);
            hits.push_back({bx, by, bw, bh, H_MODE, i});
        }
        y += bh + chh / 2;
        // the addition button
        static const char32_t* add[] = {U"Add New Frame", U"Add New Tag", U"Set Font", U"Select All"};
        std::u32string at = add[V.mode];
        if (V.mode == M_FRAME && adding) at = U"Drag a Frame";
        int abw = w - 2 * cw, abh = chh + 6 * p;
        bool hot = V.mode == M_FRAME && adding;
        c.fill(cw, y, abw, abh, hot ? gem::BLACK : gem::WHITE);
        c.frame(cw, y, abw, abh, gem::BLACK, p);
        c.frame(cw + 2 * p, y + 2 * p, abw - 4 * p, abh - 4 * p, gem::BLACK, p);
        gem::text(c, cw + (abw - gem::textW(c, at)) / 2, y + 3 * p, at, hot ? gem::WHITE : gem::BLACK);
        hits.push_back({cw, y, abw, abh, H_ADD, 0});
        y += abh + chh / 2;
        // the assignment list
        std::vector<std::u32string> items = listItems();
        static const char32_t* heads[] = {U"FILES", U"TAGS", U"TEXT ATTRIBUTES", U"DRAWING TOOLS"};
        gem::text(c, cw, y, heads[V.mode], gem::BLACK, -1, true);
        y += chh + 2 * p;
        int bottomBox = 5 * chh;
        int lh = std::max(3 * chh, H - y - bottomBox - chh);
        int rows = lh / chh;
        lh = rows * chh;
        c.frame(cw - p, y - p, abw + 2 * p, lh + 2 * p, gem::BLACK, p);
        int n = (int)items.size();
        listTop = std::clamp(listTop, 0, std::max(0, n - rows));
        int lw = abw - cw - p;
        for (int r = 0; r < rows && listTop + r < n; ++r) {
            int i = listTop + r;
            bool sel = listSelected(i);
            int ry = y + r * chh;
            if (sel) c.fill(cw, ry, lw, chh, gem::BLACK);
            gem::text(c, cw + p, ry, items[i], sel ? gem::WHITE : gem::BLACK, lw - 2 * p);
            hits.push_back({cw, ry, lw, chh, H_LIST, i});
        }
        // its scroll bar
        int sx = cw + lw;
        c.fill(sx, y, p, lh, gem::BLACK);
        gem::text(c, sx + p, y, U"↑", gem::BLACK);
        gem::text(c, sx + p, y + lh - chh, U"↓", gem::BLACK);
        hits.push_back({sx, y, cw, chh, H_LISTUP, 0});
        hits.push_back({sx, y + lh - chh, cw, chh, H_LISTDN, 0});
        if (lh > 2 * chh) gem::dither(c, sx + p, y + chh, cw - p, lh - 2 * chh, gem::WHITE, gem::GRAY);
        y += lh + chh / 2;
        // the current selection box
        gem::text(c, cw, y, U"CURRENT SELECTION:", gem::BLACK, -1, true);
        y += chh + 2 * p;
        c.frame(cw - p, y - p, abw + 2 * p, chh + 4 * p, gem::BLACK, p);
        gem::text(c, cw + p, y + p, currentSelection(), gem::BLACK, abw - 2 * p);
        y += chh + 6 * p;
        std::u32string pg = U"Page " + itou(V.ch.firstPage + V.page) + U" of " + itou(V.ch.firstPage + pageCount() - 1);
        gem::text(c, cw, y, pg, gem::BLACK, abw);
        if (!note.empty()) gem::text(c, cw, y + chh, note, gem::DGRAY, abw);
    }
    void drawModeIcon(Canvas& c, int m, int x, int y, int w, int h, uint32_t fg) {
        int cx = x + w / 2, cy = y + h / 2;
        int u = std::max(1, std::min(w, h) / 10);
        switch (m) {
            case M_FRAME: {   // a frame with its handles
                int fw = 5 * u, fh = 4 * u;
                c.frame(cx - fw, cy - fh, 2 * fw, 2 * fh, fg, p);
                for (int i = 0; i < 4; ++i) c.fill(cx - fw + (i % 2) * 2 * fw - u, cy - fh + (i / 2) * 2 * fh - u, 2 * u, 2 * u, fg);
                break;
            }
            case M_PARA:      // lines of a paragraph and its mark
                for (int i = 0; i < 4; ++i) c.fill(cx - 5 * u + (i == 0 ? 2 * u : 0), cy - 4 * u + i * 2 * u, i == 3 ? 6 * u : 10 * u, std::max(1, u / 2 + p - 1), fg);
                gem::text(c, cx + 6 * u, cy - chh / 2, U"¶", fg);
                break;
            case M_TEXT:
                gem::text(c, cx - gem::textW(c, U"abc") / 2, cy - chh / 2, U"abc", fg, -1, true);
                c.fill(cx + 2 * cw - p, cy - chh / 2, p, chh, fg);
                break;
            case M_GRAPHIC: {  // a circle and a square
                int r = 3 * u;
                for (int a = 0; a < 48; ++a) {
                    double t0 = a * 6.2832 / 48, t1 = (a + 1) * 6.2832 / 48;
                    c.line(cx - 2 * u + (int)(r * std::cos(t0)), cy - u + (int)(r * std::sin(t0)), cx - 2 * u + (int)(r * std::cos(t1)), cy - u + (int)(r * std::sin(t1)), fg);
                }
                c.frame(cx, cy - u, 6 * u, 5 * u, fg, p);
                break;
            }
        }
    }
    std::vector<std::u32string> listItems() {
        std::vector<std::u32string> v;
        switch (V.mode) {
            case M_FRAME:
                for (auto& a : V.ch.articles) v.push_back(U8(a.name));
                for (auto& pth : pictureFiles()) v.push_back(U8(baseName(pth)));
                break;
            case M_PARA: {
                int i = 0;
                for (auto& t : V.ch.sty.tags) {
                    std::u32string s = U8(t.name);
                    if (i < 9) s = U"F" + itou(i + 2) + U" " + s;
                    else s = U"   " + s;
                    v.push_back(s);
                    ++i;
                }
                break;
            }
            case M_TEXT: v = {U"Normal", U"Bold", U"Italic", U"Underline"}; break;
            case M_GRAPHIC: v = {U"Select", U"Line", U"Box", U"Circle"}; break;
        }
        return v;
    }
    std::vector<std::string> pictureFiles() {
        std::vector<std::string> v;
        for (auto& f : V.ch.frames)
            if (!f.picture.empty() && std::find(v.begin(), v.end(), f.picture) == v.end()) v.push_back(f.picture);
        return v;
    }
    bool listSelected(int i) {
        switch (V.mode) {
            case M_FRAME: {
                if (V.frame < 0) return false;
                const Frame& f = V.ch.frames[V.frame];
                int na = (int)V.ch.articles.size();
                if (i < na) return !f.article.empty() && V.ch.articles[i].name == f.article;
                auto pf = pictureFiles();
                return i - na < (int)pf.size() && pf[i - na] == f.picture;
            }
            case M_PARA: return i == curTagIndex();
            case M_TEXT: {
                vp::Para* pp = curPara();
                if (!pp) return false;
                Run r = pp->styleAt(V.caret.off);
                return i == 0 ? !r.bold && !r.italic && !r.underline : i == 1 ? r.bold : i == 2 ? r.italic : r.underline;
            }
            case M_GRAPHIC: return i == V.tool;
        }
        return false;
    }
    std::u32string currentSelection() {
        switch (V.mode) {
            case M_FRAME:
                if (V.frame == -2) return U"BASE PAGE";
                if (V.frame < 0) return U"(none)";
                {
                    const Frame& f = V.ch.frames[V.frame];
                    if (!f.article.empty()) return U8(f.article);
                    if (!f.picture.empty()) return U8(baseName(f.picture));
                    return U"EMPTY FRAME";
                }
            case M_GRAPHIC:
                if (V.graphic < 0) return U"(none)";
                return V.ch.graphics[V.graphic].kind == Graphic::LINE ? U"LINE" : V.ch.graphics[V.graphic].kind == Graphic::BOX ? U"BOX" : U"CIRCLE";
            default: {
                int t = curTagIndex();
                return t < 0 ? U"(none)" : U8(V.ch.sty.tags[t].name);
            }
        }
    }

    void drawRulers(Canvas& c, int ax, int ay, int aw, int ah) {
        int rh = chh;
        c.fill(workX, workY, workW, rh, gem::WHITE);
        c.fill(workX, workY, rulerW, workH, gem::WHITE);
        c.fill(workX, workY + rh - p, workW, p, gem::BLACK);
        c.fill(workX + rulerW - p, workY, p, workH, gem::BLACK);
        double perIn = 72 * k;
        int step = perIn >= 64 ? 8 : perIn >= 32 ? 4 : 2;
        int ox = pageX[0], oy = pageY;
        c.clip(ax, workY, aw, rh);
        for (int i = -step * 2; ; ++i) {
            double xx = ox + i * perIn / step;
            if (xx > ax + aw) break;
            if (xx < ax) continue;
            int len = i % step == 0 ? rh / 2 : (step >= 4 && i % (step / 2) == 0) ? rh / 3 : rh / 5;
            c.fill((int)xx, workY + rh - p - len, p, len, gem::BLACK);
            if (i % step == 0 && i >= 0) gem::text(c, (int)xx + 2 * p, workY, itou(i / step), gem::BLACK);
        }
        c.unclip();
        c.clip(workX, ay, rulerW, ah);
        for (int i = -step * 2; ; ++i) {
            double yy = oy + i * perIn / step;
            if (yy > ay + ah) break;
            if (yy < ay) continue;
            int len = i % step == 0 ? rulerW / 2 : (step >= 4 && i % (step / 2) == 0) ? rulerW / 3 : rulerW / 5;
            c.fill(workX + rulerW - p - len, (int)yy, len, p, gem::BLACK);
            if (i % step == 0 && i >= 0) gem::text(c, workX + p, (int)yy + p, itou(i / step), gem::BLACK);
        }
        c.unclip();
    }
    int sbX = 0, sbY = 0, sbH = 0, sbW = 0, thumbY = 0, thumbH = 0, hThumbX = 0, hThumbW = 0, totW = 0, totH = 0;
    void drawScrollbars(Canvas& c, int ax, int ay, int aw, int ah, int sbw, int sbh, int totalW, int totalH) {
        totW = totalW;
        totH = totalH;
        // vertical
        int vx = ax + aw;
        sbX = vx;
        sbY = ay;
        sbH = ah;
        sbW = sbw;
        c.fill(vx, ay, sbw, ah + sbh, gem::WHITE);
        c.fill(vx, ay, p, ah, gem::BLACK);
        gem::text(c, vx + p + p, ay, U"↑", gem::BLACK);
        gem::text(c, vx + p + p, ay + ah - chh, U"↓", gem::BLACK);
        int track = ah - 2 * chh;
        if (track > 0) {
            gem::dither(c, vx + p, ay + chh, sbw - p, track, gem::WHITE, gem::GRAY);
            thumbH = totalH <= ah ? track : std::max(chh / 2, track * ah / totalH);
            thumbY = ay + chh + (totalH <= ah ? 0 : (track - thumbH) * V.sy / std::max(1, totalH - ah));
            c.fill(vx + p, thumbY, sbw - p, thumbH, gem::WHITE);
            c.frame(vx + p, thumbY, sbw - p, thumbH, gem::BLACK, p);
        }
        // horizontal
        int hy = ay + ah;
        c.fill(ax, hy, aw, sbh, gem::WHITE);
        c.fill(ax, hy, aw + sbw, p, gem::BLACK);
        gem::text(c, ax, hy + p, U"←", gem::BLACK);
        gem::text(c, ax + aw - cw, hy + p, U"→", gem::BLACK);
        int htrack = aw - 2 * cw;
        if (htrack > 0) {
            gem::dither(c, ax + cw, hy + p, htrack, sbh - p, gem::WHITE, gem::GRAY);
            hThumbW = totalW <= aw ? htrack : std::max(cw, htrack * aw / totalW);
            hThumbX = ax + cw + (totalW <= aw ? 0 : (htrack - hThumbW) * V.sx / std::max(1, totalW - aw));
            c.fill(hThumbX, hy + p, hThumbW, sbh - p, gem::WHITE);
            c.frame(hThumbX, hy + p, hThumbW, sbh - p, gem::BLACK, p);
        }
    }

    // ---- the page
    void thickLine(Canvas& c, int x0, int y0, int x1, int y1, int t, uint32_t col) {
        bool flat = std::abs(x1 - x0) >= std::abs(y1 - y0);
        for (int i = 0; i < std::max(1, t); ++i) {
            int o = i - t / 2;
            if (flat) c.line(x0, y0 + o, x1, y1 + o, col);
            else c.line(x0 + o, y0, x1 + o, y1, col);
        }
    }
    void ellipse(Canvas& c, int x, int y, int w, int h, int t, bool fill) {
        double rx = w / 2.0, ry = h / 2.0, cx = x + rx, cy = y + ry;
        if (fill)
            for (int yy = 0; yy < h; ++yy) {
                double dy = (yy + 0.5 - ry) / ry;
                double hw = rx * std::sqrt(std::max(0.0, 1 - dy * dy));
                c.fill((int)(cx - hw), y + yy, (int)(2 * hw), 1, 0xC8C8C8);
            }
        int seg = std::max(24, (int)(rx + ry));
        for (int ti = 0; ti < std::max(1, t); ++ti) {
            double ex = rx - ti, ey = ry - ti;
            if (ex < 1 || ey < 1) break;
            for (int a = 0; a < seg; ++a) {
                double t0 = a * 6.283185 / seg, t1 = (a + 1) * 6.283185 / seg;
                c.line((int)(cx + ex * std::cos(t0)), (int)(cy + ey * std::sin(t0)), (int)(cx + ex * std::cos(t1)), (int)(cy + ey * std::sin(t1)),
                       gem::BLACK);
            }
        }
    }
    // the selection on a paragraph: [s0, s1) or nothing
    bool selIn(int art, int para, int& s0, int& s1, bool print) {
        if (print) return false;
        if (V.mode == M_PARA) {
            if (art == V.caret.art && para == V.caret.para) {
                s0 = 0;
                s1 = 1 << 30;
                return true;
            }
            return false;
        }
        if (V.mode != M_TEXT || V.caret.art != V.anchor.art || art != V.caret.art) return false;
        Caret a = V.anchor, b = V.caret;
        if (b.para < a.para || (b.para == a.para && b.off < a.off)) std::swap(a, b);
        if (a.para == b.para && a.off == b.off) return false;
        if (para < a.para || para > b.para) return false;
        s0 = para == a.para ? a.off : 0;
        s1 = para == b.para ? b.off : 1 << 30;
        return s0 < s1;
    }
    void drawPage(Canvas& c, int pg, int ox, int oy, double kk, bool print) {
        const StyleSheet& s = V.ch.sty;
        int pw = (int)std::lround(s.pageW * kk), ph = (int)std::lround(s.pageH * kk);
        int t1 = std::max(1, (int)std::lround(kk * 0.5));
        auto X = [&](double v) { return ox + (int)std::lround(v * kk); };
        auto Y = [&](double v) { return oy + (int)std::lround(v * kk); };
        if (!print) c.fill(ox + 3 * p, oy + 3 * p, pw, ph, gem::BLACK);
        c.fill(ox, oy, pw, ph, gem::WHITE);
        if (!print) c.frame(ox, oy, pw, ph, gem::BLACK, 1);
        // column guides
        if (!print && V.guides && (V.mode == M_FRAME || V.mode == M_GRAPHIC)) {
            for (auto& col : columnsOf(s)) {
                int gx = X(col.first), gw = (int)(col.second * kk), gy = Y(s.marginT), gh = (int)((s.pageH - s.marginT - s.marginB) * kk);
                for (int i = 0; i < gw; i += 4 * p) c.fill(gx + i, gy, 2 * p, 1, 0x9090C0), c.fill(gx + i, gy + gh, 2 * p, 1, 0x9090C0);
                for (int i = 0; i < gh; i += 4 * p) c.fill(gx, gy + i, 1, 2 * p, 0x9090C0), c.fill(gx + gw, gy + i, 1, 2 * p, 0x9090C0);
            }
        }
        // pictures
        for (int fi = 0; fi < (int)V.ch.frames.size(); ++fi) {
            const Frame& f = V.ch.frames[fi];
            if (f.page != pg || f.picture.empty()) continue;
            int fx = X(f.x), fy = Y(f.y), fw = (int)(f.w * kk), fh = (int)(f.h * kk);
            if (!V.pictures && !print) {
                c.line(fx, fy, fx + fw, fy + fh, gem::GRAY);
                c.line(fx + fw, fy, fx, fy + fh, gem::GRAY);
                continue;
            }
            Picture& pc = picture(f.picture);
            if (!pc.ok) {
                gem::text(c, fx + 2 * p, fy + 2 * p, U"(picture missing)", gem::DGRAY, fw - 4 * p);
                continue;
            }
            double sc = std::min((double)fw / pc.w, (double)fh / pc.h);
            int iw = std::max(1, (int)(pc.w * sc)), ih = std::max(1, (int)(pc.h * sc));
            c.image(fx + (fw - iw) / 2, fy + (fh - ih) / 2, iw, ih, pc.px.data(), pc.w, pc.h);
        }
        // the text
        if (pg < (int)L.pages.size()) {
            const PageLayout& P = L.pages[pg];
            for (const Line& l : P.lines) {
                int s0 = 0, s1 = 0;
                bool sel = selIn(l.article, l.para, s0, s1, print);
                int baseY = Y(l.y + l.baseline);
                for (const Piece& pc : l.pieces) {
                    int f = drawFont(c, pc.font, kk);
                    int tx = X(pc.x), ty = baseY - c.fontAscent(f);
                    int adv = c.text(tx, ty, pc.text, f, gem::BLACK);
                    if (pc.underline) c.fill(tx, baseY + std::max(1, (int)(kk * pc.font.size * 0.1)), adv, t1, gem::BLACK);
                }
                if (sel) {
                    int a = std::max(l.a, s0), b = std::min(l.b, s1);
                    if (a < b || (V.mode == M_PARA && l.a == l.b)) {
                        int xa = X(V.mode == M_PARA ? l.x : xOf(l, a, *mc)), xb = X(V.mode == M_PARA ? l.x + l.w : xOf(l, b, *mc));
                        if (xb <= xa) xb = xa + 4 * p;
                        c.fill(xa, Y(l.y), xb - xa, std::max(1, Y(l.y + l.height) - Y(l.y)), gem::BLACK);
                        for (const Piece& pc : l.pieces) {
                            int ia = std::max(a, pc.a), ib = std::min(b, pc.b);
                            if (V.mode == M_PARA) ia = pc.a, ib = pc.b;
                            if (ia >= ib && pc.a != pc.b) continue;
                            int f = drawFont(c, pc.font, kk);
                            std::u32string pre = pc.text.substr(0, std::max(0, ia - pc.a));
                            int tx = X(pc.x + (pre.empty() ? 0 : mc->width(pc.font, pre)));
                            std::u32string part = pc.a == pc.b ? pc.text : pc.text.substr(std::max(0, ia - pc.a), ib - ia);
                            c.text(tx, baseY - c.fontAscent(f), part, f, gem::WHITE);
                        }
                    }
                }
            }
            for (const Rule& r : P.rules) c.fill(X(r.x1), Y(r.y), std::max(1, (int)((r.x2 - r.x1) * kk)), t1, gem::BLACK);
            // headers and footers
            FontKey hf;
            hf.face = "Swiss";
            hf.size = 9;
            int f = drawFont(c, hf, kk);
            for (int i = 0; i < 3; ++i) {
                for (int hdr = 0; hdr < 2; ++hdr) {
                    const std::u32string& t = hdr ? P.header[i] : P.footer[i];
                    if (t.empty()) continue;
                    double y = hdr ? s.marginT / 2 - 6 : s.pageH - s.marginB / 2;
                    double tw = mc->width(hf, t);
                    double x = i == 0 ? s.marginL : i == 1 ? (s.pageW - tw) / 2 : s.pageW - s.marginR - tw;
                    c.text(X(x), Y(y), t, f, gem::BLACK);
                }
            }
        }
        // graphics
        for (int gi = 0; gi < (int)V.ch.graphics.size(); ++gi) {
            const Graphic& g = V.ch.graphics[gi];
            if (g.page != pg) continue;
            int t = std::max(1, (int)std::lround(g.width * kk));
            int x0 = X(std::min(g.x1, g.x2)), y0 = Y(std::min(g.y1, g.y2)), x1 = X(std::max(g.x1, g.x2)), y1 = Y(std::max(g.y1, g.y2));
            if (g.kind == Graphic::LINE) thickLine(c, X(g.x1), Y(g.y1), X(g.x2), Y(g.y2), t, gem::BLACK);
            else if (g.kind == Graphic::BOX) {
                if (g.fill) c.fill(x0, y0, x1 - x0, y1 - y0, 0xC8C8C8);
                c.frame(x0, y0, std::max(1, x1 - x0), std::max(1, y1 - y0), gem::BLACK, t);
            } else ellipse(c, x0, y0, x1 - x0, y1 - y0, t, g.fill);
            if (!print && V.mode == M_GRAPHIC && gi == V.graphic) {
                for (int hx : {x0, x1})
                    for (int hy : {y0, y1}) c.fill(hx - 3 * p, hy - 3 * p, 6 * p, 6 * p, gem::BLACK);
            }
        }
        // frames: borders, outlines in frame mode, the selected one's handles
        for (int fi = 0; fi < (int)V.ch.frames.size(); ++fi) {
            const Frame& f = V.ch.frames[fi];
            if (f.page != pg) continue;
            int fx = X(f.x), fy = Y(f.y), fw = (int)(f.w * kk), fh = (int)(f.h * kk);
            if (f.border) c.frame(fx, fy, fw, fh, gem::BLACK, t1);
            if (print) continue;
            if (V.mode == M_FRAME && !f.border) {
                for (int i = 0; i < fw; i += 4 * p) c.fill(fx + i, fy, 2 * p, 1, gem::DGRAY), c.fill(fx + i, fy + fh, 2 * p, 1, gem::DGRAY);
                for (int i = 0; i < fh; i += 4 * p) c.fill(fx, fy + i, 1, 2 * p, gem::DGRAY), c.fill(fx + fw, fy + i, 1, 2 * p, gem::DGRAY);
            }
            if (std::find(L.overflow.begin(), L.overflow.end(), fi) != L.overflow.end())
                c.fill(fx + fw - 6 * p, fy + fh - 6 * p, 6 * p, 6 * p, 0xC00000);   // more text than fits
            if (V.mode == M_FRAME && fi == V.frame) {
                for (int i = 0; i < 8; ++i) {
                    int hx = fx + (i % 3) * fw / 2, hy = fy + (i / 3 == 0 ? 0 : i / 3 == 1 ? fh / 2 : fh);
                    if (i == 3) hx = fx, hy = fy + fh / 2;
                    if (i == 4) hx = fx + fw, hy = fy + fh / 2;
                    if (i >= 5) hx = fx + (i - 5) * fw / 2, hy = fy + fh;
                    c.fill(hx - 3 * p, hy - 3 * p, 6 * p, 6 * p, gem::BLACK);
                }
            }
        }
        // a frame or graphic being drawn
        if (!print && down && (dragKind == 3 || dragKind == 5) && pg == V.page) {
            int xa = X(std::min(newX0, newX1)), ya = Y(std::min(newY0, newY1)), xb = X(std::max(newX0, newX1)), yb = Y(std::max(newY0, newY1));
            if (dragKind == 5 && V.tool == 1) c.line(X(newX0), Y(newY0), X(newX1), Y(newY1), gem::BLACK);
            else if (dragKind == 5 && V.tool == 3) ellipse(c, xa, ya, xb - xa, yb - ya, 1, false);
            else c.frame(xa, ya, std::max(1, xb - xa), std::max(1, yb - ya), gem::BLACK, 1);
        }
        // the text cursor
        if (!print && V.mode == M_TEXT && c.caretOn) {
            int lp = 0;
            const Line* cl = caretLine(lp);
            if (cl && lp == pg) {
                int cx = X(xOf(*cl, V.caret.off, *mc));
                c.fill(cx, Y(cl->y), std::max(2, p * 2), std::max(1, (int)(cl->height * kk)), gem::BLACK);
            }
        }
    }
    // the line the text cursor is on, and its page
    const Line* caretLine(int& page) {
        const Line* best = nullptr;
        for (int pg = 0; pg < (int)L.pages.size(); ++pg)
            for (const Line& l : L.pages[pg].lines) {
                if (l.article != V.caret.art || l.para != V.caret.para) continue;
                if (V.caret.off >= l.a && (V.caret.off < l.b || l.last || (l.a == l.b))) {
                    page = pg;
                    return &l;
                }
                if (V.caret.off >= l.a) {
                    best = &l;
                    page = pg;
                }
            }
        return best;
    }

    // ---------------------------------------------------------------- text editing
    bool follow = false;          // show the page the text cursor is on (after the next layout)
    int lastEdit = 0;             // 1 typing (one undo step for a run of typing)
    Article* art() { return V.caret.art >= 0 && V.caret.art < (int)V.ch.articles.size() ? &V.ch.articles[V.caret.art] : nullptr; }
    void clampCaret(Caret& c) {
        if (c.art < 0 || c.art >= (int)V.ch.articles.size()) return;
        Article& a = V.ch.articles[c.art];
        if (a.paras.empty()) a.paras.push_back(vp::Para());
        c.para = std::clamp(c.para, 0, (int)a.paras.size() - 1);
        c.off = std::clamp(c.off, 0, a.paras[c.para].length());
    }
    bool hasSel() const {
        return V.caret.art == V.anchor.art && (V.caret.para != V.anchor.para || V.caret.off != V.anchor.off);
    }
    void orderedSel(Caret& a, Caret& b) const {
        a = V.anchor;
        b = V.caret;
        if (b.para < a.para || (b.para == a.para && b.off < a.off)) std::swap(a, b);
    }
    void editStep(int kind) {
        if (kind != 1 || lastEdit != 1) snapshot();
        lastEdit = kind;
    }
    void deleteSel() {
        Article* a = art();
        if (!a || !hasSel()) return;
        Caret s, e;
        orderedSel(s, e);
        if (s.para == e.para) a->paras[s.para].erase(s.off, e.off);
        else {
            a->paras[s.para].erase(s.off, a->paras[s.para].length());
            a->paras[e.para].erase(0, e.off);
            a->paras[s.para].append(a->paras[e.para]);
            a->paras.erase(a->paras.begin() + s.para + 1, a->paras.begin() + e.para + 1);
        }
        V.caret = V.anchor = s;
        touch(s.art);
    }
    std::u32string selText() {
        Article* a = art();
        if (!a || !hasSel()) return U"";
        Caret s, e;
        orderedSel(s, e);
        std::u32string out;
        for (int pi = s.para; pi <= e.para; ++pi) {
            std::u32string t = a->paras[pi].plain();
            int x0 = pi == s.para ? s.off : 0, x1 = pi == e.para ? e.off : (int)t.size();
            out += t.substr(x0, x1 - x0);
            if (pi < e.para) out += U"\r\n";
        }
        return out;
    }
    void insertText(const std::u32string& t) {
        Article* a = art();
        if (!a) return;
        deleteSel();
        clampCaret(V.caret);
        size_t i = 0;
        while (i <= t.size()) {
            size_t e = t.find_first_of(U"\r\n", i);
            std::u32string part = t.substr(i, e == std::u32string::npos ? std::u32string::npos : e - i);
            vp::Para& p0 = a->paras[V.caret.para];
            p0.insert(V.caret.off, part);
            V.caret.off += (int)part.size();
            if (e == std::u32string::npos) break;
            vp::Para rest = a->paras[V.caret.para].split(V.caret.off);
            a->paras.insert(a->paras.begin() + V.caret.para + 1, rest);
            ++V.caret.para;
            V.caret.off = 0;
            i = e + 1;
            if (t[e] == U'\r' && i < t.size() && t[i] == U'\n') ++i;
        }
        V.anchor = V.caret;
        touch(V.caret.art);
        follow = true;
    }
    void typeChar(char32_t ch) {
        if (!art()) return;
        editStep(1);
        Article* a = art();
        deleteSel();
        clampCaret(V.caret);
        a->paras[V.caret.para].insert(V.caret.off, std::u32string(1, ch));
        ++V.caret.off;
        V.anchor = V.caret;
        touch(V.caret.art);
        follow = true;
    }
    void newPara() {
        Article* a = art();
        if (!a) return;
        editStep(2);
        deleteSel();
        clampCaret(V.caret);
        vp::Para rest = a->paras[V.caret.para].split(V.caret.off);
        a->paras.insert(a->paras.begin() + V.caret.para + 1, rest);
        ++V.caret.para;
        V.caret.off = 0;
        V.anchor = V.caret;
        touch(V.caret.art);
        follow = true;
    }
    void backspace(bool forward) {
        Article* a = art();
        if (!a) return;
        editStep(2);
        if (hasSel()) {
            deleteSel();
            follow = true;
            return;
        }
        clampCaret(V.caret);
        vp::Para& p0 = a->paras[V.caret.para];
        if (!forward) {
            if (V.caret.off > 0) {
                p0.erase(V.caret.off - 1, V.caret.off);
                --V.caret.off;
            } else if (V.caret.para > 0) {
                vp::Para& prev = a->paras[V.caret.para - 1];
                int n = prev.length();
                prev.append(p0);
                a->paras.erase(a->paras.begin() + V.caret.para);
                --V.caret.para;
                V.caret.off = n;
            }
        } else {
            if (V.caret.off < p0.length()) p0.erase(V.caret.off, V.caret.off + 1);
            else if (V.caret.para + 1 < (int)a->paras.size()) {
                p0.append(a->paras[V.caret.para + 1]);
                a->paras.erase(a->paras.begin() + V.caret.para + 1);
            }
        }
        V.anchor = V.caret;
        touch(V.caret.art);
        follow = true;
    }
    void setAttr(int what) {
        Article* a = art();
        if (!a) return;
        if (!hasSel()) {
            note = U"Select some text first (drag across it, or Shift + arrows)";
            return;
        }
        snapshot();
        lastEdit = 0;
        Caret s, e;
        orderedSel(s, e);
        // turning on unless the start already has it
        Run st = a->paras[s.para].styleAt(s.off + 1);
        bool on = what == 0 ? !st.bold : what == 1 ? !st.italic : what == 2 ? !st.underline : false;
        for (int pi = s.para; pi <= e.para; ++pi) {
            int x0 = pi == s.para ? s.off : 0, x1 = pi == e.para ? e.off : a->paras[pi].length();
            a->paras[pi].setStyle(x0, x1, what, on);
        }
        touch(V.caret.art);
    }
    // lines of the cursor's article in reading order
    std::vector<std::pair<int, const Line*>> articleLines() {
        std::vector<std::pair<int, const Line*>> v;
        for (int pg = 0; pg < (int)L.pages.size(); ++pg)
            for (const Line& l : L.pages[pg].lines)
                if (l.article == V.caret.art) v.push_back({pg, &l});
        return v;
    }
    void moveCaret(int vk, bool shift, bool ctrl) {
        Article* a = art();
        if (!a) return;
        clampCaret(V.caret);
        lastEdit = 0;
        Caret& c = V.caret;
        switch (vk) {
            case VK_LEFT:
                if (ctrl) {
                    std::u32string t = a->paras[c.para].plain();
                    while (c.off > 0 && t[c.off - 1] == U' ') --c.off;
                    while (c.off > 0 && t[c.off - 1] != U' ') --c.off;
                } else if (c.off > 0) --c.off;
                else if (c.para > 0) {
                    --c.para;
                    c.off = a->paras[c.para].length();
                }
                break;
            case VK_RIGHT:
                if (ctrl) {
                    std::u32string t = a->paras[c.para].plain();
                    while (c.off < (int)t.size() && t[c.off] != U' ') ++c.off;
                    while (c.off < (int)t.size() && t[c.off] == U' ') ++c.off;
                } else if (c.off < a->paras[c.para].length()) ++c.off;
                else if (c.para + 1 < (int)a->paras.size()) {
                    ++c.para;
                    c.off = 0;
                }
                break;
            case VK_UP:
            case VK_DOWN: {
                auto ls = articleLines();
                int lp = 0;
                const Line* cl = caretLine(lp);
                if (!cl) break;
                int i = 0;
                for (; i < (int)ls.size(); ++i)
                    if (ls[i].second == cl) break;
                int j = i + (vk == VK_UP ? -1 : 1);
                if (j < 0 || j >= (int)ls.size()) break;
                double x = xOf(*cl, c.off, *mc);
                const Line* nl = ls[j].second;
                c.para = nl->para;
                c.off = offsetAt(*nl, x, *mc);
                break;
            }
            case VK_HOME:
                if (ctrl) c.para = c.off = 0;
                else {
                    int lp = 0;
                    if (const Line* cl = caretLine(lp)) c.off = cl->a;
                }
                break;
            case VK_END:
                if (ctrl) {
                    c.para = (int)a->paras.size() - 1;
                    c.off = a->paras[c.para].length();
                } else {
                    int lp = 0;
                    if (const Line* cl = caretLine(lp)) c.off = cl->last ? cl->b : std::max(cl->a, cl->b - 1);
                }
                break;
        }
        if (!shift) V.anchor = V.caret;
        follow = true;
    }
    void followCaret() {
        follow = false;
        if (V.mode != M_TEXT && V.mode != M_PARA) return;
        int lp = 0;
        const Line* cl = caretLine(lp);
        if (!cl) return;
        if (V.view == V_FACING) {
            if (lp < firstShown || lp > firstShown + 1) V.page = lp;
            return;
        }
        if (lp != V.page) {
            V.page = lp;
            V.sy = 0;
        }
        // scroll so the line is in sight
        int ly = (int)(cl->y * k), lh = (int)(cl->height * k);
        int top = 10 * p + ly - V.sy;
        int ah = areaH();
        if (ah <= 0) return;
        if (top < 0) V.sy = std::max(0, 10 * p + ly - ah / 3);
        else if (top + lh > ah) V.sy = 10 * p + ly + lh - ah * 2 / 3;
    }
    // clipboard
    void setClip(const std::u32string& t) {
        if (!OpenClipboard((HWND)A.hwnd)) return;
        EmptyClipboard();
        std::wstring w = toW(t);
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
        if (h) {
            memcpy(GlobalLock(h), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(h);
            SetClipboardData(CF_UNICODETEXT, h);
        }
        CloseClipboard();
    }
    std::u32string getClip() {
        std::u32string r;
        if (!OpenClipboard((HWND)A.hwnd)) return r;
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* w = (const wchar_t*)GlobalLock(h)) {
                r = fromW(w);
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
        return r;
    }
    bool haveFrameClip = false;
    Frame frameClip;
    void cut(bool keep) {
        if (V.mode == M_TEXT) {
            if (!hasSel()) return;
            setClip(selText());
            if (!keep) {
                editStep(2);
                deleteSel();
                follow = true;
            }
        } else if (V.mode == M_FRAME && V.frame >= 0) {
            frameClip = V.ch.frames[V.frame];
            haveFrameClip = true;
            if (!keep) {
                snapshot();
                V.ch.frames.erase(V.ch.frames.begin() + V.frame);
                V.frame = -1;
                changed();
            }
        } else if (V.mode == M_GRAPHIC && V.graphic >= 0 && !keep) {
            snapshot();
            V.ch.graphics.erase(V.ch.graphics.begin() + V.graphic);
            V.graphic = -1;
            changed();
        }
    }
    void paste() {
        if (V.mode == M_TEXT) {
            std::u32string t = getClip();
            if (t.empty()) return;
            editStep(2);
            insertText(t);
        } else if (V.mode == M_FRAME && haveFrameClip) {
            snapshot();
            Frame f = frameClip;
            f.page = V.page;
            V.ch.frames.push_back(f);
            V.frame = (int)V.ch.frames.size() - 1;
            changed();
        }
    }

    // ---------------------------------------------------------------- hit testing
    bool toPage(int x, int y, int& pg, double& px, double& py) {
        if (x < areaX() || y < areaY() || x >= areaX() + areaW() || y >= areaY() + areaH()) return false;
        for (int i = 0; i < pagesShown; ++i) {
            int q = firstShown + i;
            if (q < 0 || q >= pageCount()) continue;
            double ox = pageX[i], ow = V.ch.sty.pageW * k;
            if ((x >= ox - 20 && x < ox + ow + 20) || pagesShown == 1) {
                pg = q;
                px = (x - ox) / k;
                py = (y - pageY) / k;
                return true;
            }
        }
        return false;
    }
    bool hitText(int pg, double x, double y, Caret& out) {
        if (pg >= (int)L.pages.size()) return false;
        const Line* best = nullptr;
        double bestD = 1e18;
        for (const Line& l : L.pages[pg].lines) {
            double dy = y < l.y ? l.y - y : y > l.y + l.height ? y - l.y - l.height : 0;
            double dx = x < l.x ? l.x - x : x > l.x + l.w ? x - l.x - l.w : 0;
            double d = dy * 4 + dx;
            if (d < bestD) {
                bestD = d;
                best = &l;
            }
        }
        if (!best || bestD > 200) return false;
        out.art = best->article;
        out.para = best->para;
        out.off = offsetAt(*best, x, *mc);
        return true;
    }
    int hitFrame(int pg, double x, double y) {
        for (int i = (int)V.ch.frames.size() - 1; i >= 0; --i) {
            const Frame& f = V.ch.frames[i];
            if (f.page == pg && x >= f.x - 2 && x <= f.x + f.w + 2 && y >= f.y - 2 && y <= f.y + f.h + 2) return i;
        }
        return -1;
    }
    // which of the selected frame's eight handles: 1..8 (0 none)
    int hitHandle(double x, double y) {
        if (V.frame < 0) return 0;
        const Frame& f = V.ch.frames[V.frame];
        double tol = 5 * p / k;
        double hx[3] = {f.x, f.x + f.w / 2, f.x + f.w}, hy[3] = {f.y, f.y + f.h / 2, f.y + f.h};
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i) {
                if (i == 1 && j == 1) continue;
                if (std::fabs(x - hx[i]) <= tol && std::fabs(y - hy[j]) <= tol) return 1 + j * 3 + i;
            }
        return 0;
    }
    int hitGraphic(int pg, double x, double y) {
        double tol = 4;
        for (int i = (int)V.ch.graphics.size() - 1; i >= 0; --i) {
            const Graphic& g = V.ch.graphics[i];
            if (g.page != pg) continue;
            double x0 = std::min(g.x1, g.x2) - tol, x1 = std::max(g.x1, g.x2) + tol, y0 = std::min(g.y1, g.y2) - tol, y1 = std::max(g.y1, g.y2) + tol;
            if (x < x0 || x > x1 || y < y0 || y > y1) continue;
            if (g.kind == Graphic::LINE) {
                double dx = g.x2 - g.x1, dy = g.y2 - g.y1, len = std::sqrt(dx * dx + dy * dy);
                double d = len < 0.01 ? 0 : std::fabs(dy * (x - g.x1) - dx * (y - g.y1)) / len;
                if (d > tol + g.width) continue;
            }
            return i;
        }
        return -1;
    }

public:
    // ---------------------------------------------------------------- keys
    // GEM ran Ventura: quitting a chapter opened from the GEM Desktop goes back there (after the
    // event, as the look is replaced)
    bool backToGem = false;
    bool afterEvent() {
        if (!backToGem) return false;
        backToGem = false;
        A.switchTheme(TH_GEMDESK);  // this look is gone: nothing may follow
        return true;
    }
    void onKey(const Key& k) override {
        onKey0(k);
        afterEvent();
    }
    void onChar(char32_t ch) override {
        onChar0(ch);
        afterEvent();
    }
    void onMouse(int x, int y, MouseEv ev) override {
        onMouse0(x, y, ev);
        afterEvent();
    }
    void onKey0(const Key& k0) {
        Key kk = k0;
        if (kk.vk == VK_SHIFT || kk.vk == VK_CONTROL || kk.vk == VK_MENU) return;
        eat = false;
        if (dlg) {
            dlg->key(kk);
            if (kk.vk == VK_RETURN || kk.vk == VK_ESCAPE || kk.vk == VK_TAB) eat = true;
            settle();
            return;
        }
        int r = mb.key(kk);
        if (r > 0) {
            eat = true;
            run(r);
            settle();
            return;
        }
        if (r < 0) {
            eat = true;
            return;
        }
        note.clear();
        if (kk.ctrl && !kk.alt) {
            int cmd = 0;
            switch (kk.vk) {
                case 'U': cmd = C_MFRAME; break;
                case 'I': cmd = C_MPARA; break;
                case 'O': cmd = C_MTEXT; break;
                case 'P': cmd = C_MGRAPHIC; break;
                case 'R': cmd = C_REDUCED; break;
                case 'N': cmd = C_NORMAL; break;
                case 'E': cmd = C_ENLARGED; break;
                case 'W': cmd = C_SIDEBAR; break;
                case 'G': cmd = C_GOTO; break;
                case 'S': cmd = C_SAVE; break;
                case 'L': cmd = C_LOAD; break;
                case 'Z': cmd = C_UNDO; break;
                case 'X': cmd = C_CUT; break;
                case 'C': cmd = C_COPY; break;
                case 'V': cmd = C_PASTE; break;
                case 'A': cmd = C_SELALL; break;
            }
            if (cmd) {
                eat = true;
                run(cmd);
                settle();
                return;
            }
        }
        switch (kk.vk) {
            case VK_PRIOR:
                V.page = std::max(0, V.page - (V.view == V_FACING ? 2 : 1));
                V.sy = 0;
                return;
            case VK_NEXT:
                V.page = std::min(pageCount() - 1, V.page + (V.view == V_FACING ? 2 : 1));
                V.sy = 0;
                return;
            case VK_DELETE:
                if (kk.shift) {
                    cut(true);
                    return;
                }
                if (V.mode == M_TEXT) backspace(true);
                else cut(false);
                return;
            case VK_INSERT:
                if (kk.ctrl) cut(true);
                else paste();
                return;
            case VK_ESCAPE:
                eat = true;
                adding = false;
                if (V.mode == M_TEXT) V.anchor = V.caret;
                return;
        }
        if (V.mode == M_TEXT) {
            switch (kk.vk) {
                case VK_LEFT:
                case VK_RIGHT:
                case VK_UP:
                case VK_DOWN:
                case VK_HOME:
                case VK_END: moveCaret(kk.vk, kk.shift, kk.ctrl); return;
                case VK_RETURN: eat = true; newPara(); return;
                case VK_BACK: eat = true; backspace(false); return;
            }
            return;
        }
        if (V.mode == M_PARA) {
            if (kk.vk >= VK_F2 && kk.vk <= VK_F10) {
                applyTag(kk.vk - VK_F2);
                return;
            }
            Article* a = art();
            if (!a) return;
            if (kk.vk == VK_UP && V.caret.para > 0) --V.caret.para, V.caret.off = 0, follow = true;
            if (kk.vk == VK_DOWN && V.caret.para + 1 < (int)a->paras.size()) ++V.caret.para, V.caret.off = 0, follow = true;
            V.anchor = V.caret;
            return;
        }
        if (V.mode == M_FRAME && V.frame >= 0 && (kk.vk == VK_LEFT || kk.vk == VK_RIGHT || kk.vk == VK_UP || kk.vk == VK_DOWN)) {
            // nudge the frame a point at a time (Shift: a pica)
            snapshot();
            double d = kk.shift ? 12 : 1;
            Frame& f = V.ch.frames[V.frame];
            if (kk.vk == VK_LEFT) f.x -= d;
            if (kk.vk == VK_RIGHT) f.x += d;
            if (kk.vk == VK_UP) f.y -= d;
            if (kk.vk == VK_DOWN) f.y += d;
            changed();
        }
    }
    void onChar0(char32_t ch) {
        if (eat) {
            eat = false;
            return;
        }
        if (dlg) {
            dlg->chr(ch);
            settle();
            return;
        }
        if (mb.active()) return;
        if (V.mode == M_TEXT && ch >= 32 && ch != 127) typeChar(ch);
    }
    void onWheel(int lines) override {
        if (dlg || mb.active()) return;
        int before = V.sy;
        V.sy -= lines * 3 * chh;
        V.sy = std::max(0, V.sy);
        if (totH <= areaH() || (V.sy == before && lines != 0)) {
            // the page fits (or the end is reached): the wheel turns pages
            if (lines < 0 && V.page + 1 < pageCount() && (totH <= areaH() || V.sy >= totH - areaH())) {
                V.page += V.view == V_FACING ? 2 : 1;
                V.page = std::min(V.page, pageCount() - 1);
                V.sy = 0;
            } else if (lines > 0 && V.page > 0 && before == 0) {
                V.page = std::max(0, V.page - (V.view == V_FACING ? 2 : 1));
                V.sy = totH > areaH() ? totH : 0;
            }
        }
    }

private:
    bool eat = false;
    void applyTag(int i) {
        if (i < 0 || i >= (int)V.ch.sty.tags.size()) return;
        Article* a = art();
        if (!a) return;
        snapshot();
        lastEdit = 0;
        Caret s, e;
        orderedSel(s, e);
        if (V.mode != M_TEXT) s = e = V.caret;
        for (int pi = s.para; pi <= e.para && pi < (int)a->paras.size(); ++pi) a->paras[pi].tag = V.ch.sty.tags[i].name;
        touch(V.caret.art);
        follow = true;
    }

public:
    // ---------------------------------------------------------------- the mouse
    void onMouse0(int x, int y, MouseEv ev) {
        if (dlg) {
            dlg->mouse(x, y, ev);
            settle();
            return;
        }
        int r = mb.mouse(x, y, ev);
        if (r > 0) {
            run(r);
            settle();
            return;
        }
        if (r < 0) return;
        if (ev == ME_DOWN || ev == ME_DBL) note.clear();
        // the title bar's close box
        if ((ev == ME_DOWN) && y >= titleY && y < titleY + titleH) {
            if (x < cw * 2 + 2 * p) run(C_QUIT);
            else if (x >= W - cw * 2 - 2 * p) A.toggleFullscreen();
            settle();
            return;
        }
        // the side-bar
        if (V.sidebar && x < sideW && (ev == ME_DOWN || ev == ME_DBL)) {
            for (const Hit& h : hits)
                if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
                    sideClick(h.what, h.arg, ev == ME_DBL);
                    settle();
                    return;
                }
            return;
        }
        // the scroll bars
        if (ev == ME_DOWN && x >= sbX && x < sbX + sbW && y >= sbY && y < sbY + sbH) {
            if (y < sbY + chh) V.sy -= 3 * chh;
            else if (y >= sbY + sbH - chh) V.sy += 3 * chh;
            else if (y >= thumbY && y < thumbY + thumbH) {
                down = true;
                dragKind = 7;
                dragY0 = y - thumbY;
            } else V.sy += y < thumbY ? -areaH() : areaH();
            V.sy = std::max(0, V.sy);
            return;
        }
        if (ev == ME_DOWN && y >= areaY() + areaH() && y < areaY() + areaH() + chh && x >= areaX() && x < areaX() + areaW()) {
            if (x < areaX() + cw) V.sx -= 3 * cw;
            else if (x >= areaX() + areaW() - cw) V.sx += 3 * cw;
            else V.sx += x < hThumbX ? -areaW() : areaW();
            V.sx = std::max(0, V.sx);
            return;
        }
        if (ev == ME_MOVE && down && dragKind == 7) {
            int track = sbH - 2 * chh - thumbH;
            if (track > 0) V.sy = (int)((y - dragY0 - sbY - chh) * (double)std::max(0, totH - areaH()) / track);
            V.sy = std::max(0, V.sy);
            return;
        }
        if (ev == ME_UP && dragKind == 7) {
            down = false;
            dragKind = 0;
            return;
        }
        pageMouse(x, y, ev);
    }

private:
    void sideClick(int what, int arg, bool dbl) {
        switch (what) {
            case H_MODE: setMode(arg); return;
            case H_LISTUP: listTop = std::max(0, listTop - 1); return;
            case H_LISTDN: ++listTop; return;
            case H_ADD:
                if (V.mode == M_FRAME) {
                    adding = !adding;
                    note = adding ? U"Drag on the page to draw the new frame" : U"";
                } else if (V.mode == M_PARA) run(C_TAGLIST);
                else if (V.mode == M_TEXT) run(C_FONT);
                else {
                    note = U"Graphics on this page: " + itou((long long)std::count_if(V.ch.graphics.begin(), V.ch.graphics.end(),
                                                                                       [this](const Graphic& g) { return g.page == V.page; }));
                }
                return;
            case H_LIST:
                switch (V.mode) {
                    case M_FRAME: assignFile(arg); return;
                    case M_PARA: applyTag(arg); return;
                    case M_TEXT: setAttr(arg == 0 ? 3 : arg - 1); return;
                    case M_GRAPHIC: V.tool = arg; return;
                }
                return;
        }
        (void)dbl;
    }
    void assignFile(int i) {
        if (V.frame == -1) {
            note = U"Select a frame (or the page) first";
            return;
        }
        int na = (int)V.ch.articles.size();
        snapshot();
        if (V.frame == -2) {   // the base page takes text only
            if (i < na) V.ch.main = V.ch.articles[i].name;
            else note = U"Pictures go into frames, not the page itself";
        } else {
            Frame& f = V.ch.frames[V.frame];
            if (i < na) {
                if (V.ch.articles[i].name == V.ch.main) {
                    note = U"That file is on the base page already";
                    return;
                }
                f.article = V.ch.articles[i].name;
                f.picture.clear();
            } else {
                auto pf = pictureFiles();
                if (i - na < (int)pf.size()) {
                    f.picture = pf[i - na];
                    f.article.clear();
                }
            }
        }
        changed();
    }
    void setMode(int m) {
        V.mode = m;
        A.setOpt("vp.mode", m);
        adding = false;
        listTop = 0;
        if (m == M_TEXT || m == M_PARA) {
            if (!art()) {
                int mi = V.ch.articleIndex(V.ch.main);
                V.caret.art = mi >= 0 ? mi : 0;
                V.caret.para = V.caret.off = 0;
            }
            V.anchor = V.caret;
        }
    }
    void pageMouse(int x, int y, MouseEv ev) {
        int pg = 0;
        double px = 0, py = 0;
        bool on = toPage(x, y, pg, px, py);
        if (ev == ME_DOWN || ev == ME_DBL) {
            if (!on) {
                if (V.mode == M_FRAME) V.frame = -1;
                return;
            }
            if (pg != V.page && V.view != V_FACING) V.page = pg;
            if (V.view == V_FACING) V.page = pg;
            down = true;
            dragX0 = px;
            dragY0 = py;
            switch (V.mode) {
                case M_TEXT: {
                    Caret c;
                    if (!hitText(pg, px, py, c)) {
                        down = false;
                        return;
                    }
                    V.caret = c;
                    lastEdit = 0;
                    if (ev == ME_DBL) {   // the word
                        std::u32string t = V.ch.articles[c.art].paras[c.para].plain();
                        int a = c.off, b = c.off;
                        while (a > 0 && t[a - 1] != U' ') --a;
                        while (b < (int)t.size() && t[b] != U' ') ++b;
                        V.anchor = V.caret;
                        V.anchor.off = a;
                        V.caret.off = b;
                        down = false;
                        return;
                    }
                    V.anchor = V.caret;
                    dragKind = 4;
                    return;
                }
                case M_PARA: {
                    Caret c;
                    if (hitText(pg, px, py, c)) {
                        V.caret = V.anchor = c;
                    }
                    down = false;
                    return;
                }
                case M_FRAME: {
                    if (adding) {
                        snapshot();
                        dragKind = 3;
                        newX0 = newX1 = px;
                        newY0 = newY1 = py;
                        return;
                    }
                    int h = hitHandle(px, py);
                    if (h && V.ch.frames[V.frame].page == pg) {
                        snapshot();
                        dragKind = 2;
                        dragHandle = h;
                        dragFrame0 = V.ch.frames[V.frame];
                        return;
                    }
                    int f = hitFrame(pg, px, py);
                    if (f >= 0) {
                        V.frame = f;
                        snapshot();
                        dragKind = 1;
                        dragFrame0 = V.ch.frames[f];
                        movedSinceDown = false;
                        return;
                    }
                    V.frame = -2;
                    down = false;
                    return;
                }
                case M_GRAPHIC: {
                    if (V.tool == 0) {
                        int g = hitGraphic(pg, px, py);
                        V.graphic = g;
                        if (g >= 0) {
                            snapshot();
                            dragKind = 6;
                            dragG0 = V.ch.graphics[g];
                            movedSinceDown = false;
                        } else down = false;
                        return;
                    }
                    snapshot();
                    dragKind = 5;
                    newX0 = newX1 = px;
                    newY0 = newY1 = py;
                    return;
                }
            }
            return;
        }
        if (ev == ME_MOVE && down) {
            if (!on && dragKind != 1 && dragKind != 2) return;
            double dx = px - dragX0, dy = py - dragY0;
            switch (dragKind) {
                case 1: {
                    Frame& f = V.ch.frames[V.frame];
                    f.x = std::round(dragFrame0.x + dx);
                    f.y = std::round(dragFrame0.y + dy);
                    movedSinceDown = true;
                    changed();
                    break;
                }
                case 2: {
                    Frame& f = V.ch.frames[V.frame];
                    Frame o = dragFrame0;
                    int hx = (dragHandle - 1) % 3, hy = (dragHandle - 1) / 3;
                    double x0 = o.x, y0 = o.y, x1 = o.x + o.w, y1 = o.y + o.h;
                    if (hx == 0) x0 = std::min(x1 - 6, o.x + dx);
                    if (hx == 2) x1 = std::max(x0 + 6, o.x + o.w + dx);
                    if (hy == 0) y0 = std::min(y1 - 6, o.y + dy);
                    if (hy == 2) y1 = std::max(y0 + 6, o.y + o.h + dy);
                    f.x = std::round(x0);
                    f.y = std::round(y0);
                    f.w = std::round(x1 - x0);
                    f.h = std::round(y1 - y0);
                    changed();
                    break;
                }
                case 3:
                case 5:
                    newX1 = px;
                    newY1 = py;
                    break;
                case 4: {
                    Caret c;
                    if (hitText(pg, px, py, c) && c.art == V.anchor.art) V.caret = c;
                    break;
                }
                case 6: {
                    Graphic& g = V.ch.graphics[V.graphic];
                    g.x1 = std::round(dragG0.x1 + dx);
                    g.x2 = std::round(dragG0.x2 + dx);
                    g.y1 = std::round(dragG0.y1 + dy);
                    g.y2 = std::round(dragG0.y2 + dy);
                    movedSinceDown = true;
                    changed();
                    break;
                }
            }
            return;
        }
        if (ev == ME_UP && down) {
            down = false;
            if (dragKind == 3) {
                double x0 = std::min(newX0, newX1), y0 = std::min(newY0, newY1), w = std::fabs(newX1 - newX0), h = std::fabs(newY1 - newY0);
                if (w < 6 || h < 6) {   // a click: a 2 x 1.5 inch frame
                    w = 144;
                    h = 108;
                }
                Frame f;
                f.page = V.page;
                f.x = std::round(x0);
                f.y = std::round(y0);
                f.w = std::round(w);
                f.h = std::round(h);
                V.ch.frames.push_back(f);
                V.frame = (int)V.ch.frames.size() - 1;
                adding = false;
                note = U"Now pick a file in the list for it, or File > Load Text/Picture";
                changed();
            } else if (dragKind == 5) {
                Graphic g;
                g.kind = V.tool == 1 ? Graphic::LINE : V.tool == 2 ? Graphic::BOX : Graphic::CIRCLE;
                g.page = V.page;
                g.x1 = std::round(newX0);
                g.y1 = std::round(newY0);
                g.x2 = std::round(newX1);
                g.y2 = std::round(newY1);
                if (std::fabs(g.x2 - g.x1) + std::fabs(g.y2 - g.y1) < 3) {
                    V.undo.pop_back();
                } else {
                    V.ch.graphics.push_back(g);
                    V.graphic = (int)V.ch.graphics.size() - 1;
                    changed();
                }
            } else if ((dragKind == 1 || dragKind == 6) && !movedSinceDown && !V.undo.empty()) {
                V.undo.pop_back();   // a click, not a move: nothing to undo
            }
            dragKind = 0;
        }
    }
    bool movedSinceDown = false;

    // ---------------------------------------------------------------- commands
    std::u32string inches(double pts) { return U8(fmt(pts / 72.0, 3)); }
    static double num(const std::u32string& s, double def) {
        std::string t = toUtf8(s);
        char* end = nullptr;
        double v = strtod(t.c_str(), &end);
        return end == t.c_str() ? def : v;
    }
    void run(int cmd) {
        switch (cmd) {
            case C_ABOUT:
                message(1, U"VENTURA PUBLISHER\n\nThe desktop publisher of 1988, under GEM,\nas a RetroWrite look. Chapters, style sheets,\n"
                           U"tags, frames and real type - set here and\nprinted on any Windows printer.");
                return;
            case C_KEYS:
                message(1, U"Ctrl+U Frame  Ctrl+I Paragraph  Ctrl+O Text  Ctrl+P Graphic\n"
                           U"Ctrl+R Reduced  Ctrl+N Normal  Ctrl+E Enlarged  Ctrl+W Side-bar\n"
                           U"PgUp / PgDn  turn pages     Ctrl+G  go to a page\n"
                           U"Del cut   Shift+Del copy   Ins paste   Ctrl+Z undo\n"
                           U"F2-F10 apply the first nine tags (Paragraph mode)\n"
                           U"Ctrl+S save   Ctrl+L load text or a picture   F10 menus");
                return;
            case C_LOOK: A.openLookPicker(); return;
            case C_NEW: askSave([this] { newChapter(); }); return;
            case C_OPEN:
                askSave([this] {
                    show(gem::fileSelector(U"Open a chapter:", V.lastDir, L"*.CHP", L"", [this](const std::wstring& p) {
                        std::string err;
                        V.lastDir = WS(dirOf(NS(p)));
                        if (!openChapter(NS(p), err)) message(3, U8(err));
                    }));
                });
                return;
            case C_SAVE: {
                std::string err;
                if (!saveChapter(err)) message(3, U8(err));
                else note = U"Saved " + U8(baseName(V.ch.path));
                return;
            }
            case C_SAVEAS:
                show(gem::fileSelector(U"Save the chapter as:", WS(dirOf(V.ch.path)), L"*.CHP", WS(baseName(V.ch.path)), [this](const std::wstring& p) {
                    std::wstring path = p;
                    if (extOf(path).empty()) path += L".CHP";
                    V.ch.path = NS(path);
                    std::string err;
                    if (!saveChapter(err)) message(3, U8(err));
                }));
                return;
            case C_ABANDON:
                show(gem::alert(2, U"Abandon the changes and go back to\nthe chapter as it was last saved?", {U"OK", U"Cancel"}, [this](int b) {
                    if (b != 0) return;
                    std::string err;
                    if (!openChapter(V.ch.path, err)) newChapter();
                }));
                return;
            case C_LOAD: loadDialog(); return;
            case C_LOADSTY:
                show(gem::fileSelector(U"Load a style sheet:", WS(dirOf(V.ch.styPath)), L"*.STY", L"", [this](const std::wstring& p) {
                    std::string text, err;
                    StyleSheet s;
                    if (!readFile(NS(p), text) || !parseStyle(text, s, err)) {
                        message(3, U"That style sheet can't be read.\n" + U8(err));
                        return;
                    }
                    snapshot();
                    V.ch.sty = s;
                    V.ch.styPath = NS(p);
                    changed();
                }));
                return;
            case C_SAVESTY:
                show(gem::fileSelector(U"Save the style sheet as:", WS(dirOf(V.ch.styPath)), L"*.STY", L"", [this](const std::wstring& p) {
                    std::wstring path = p;
                    if (extOf(path).empty()) path += L".STY";
                    if (!writeFile(NS(path), writeStyle(V.ch.sty))) message(3, U"Can't write " + fromW(path));
                    else {
                        V.ch.styPath = NS(path);
                        changed();
                    }
                }));
                return;
            case C_PRINT: printPages(); return;
            case C_EXPORT: {
                std::wstring def = WS(baseName(V.ch.path));
                def = def.substr(0, def.find(L'.')) + L"_P" + std::to_wstring(V.ch.firstPage + V.page) + L".BMP";
                show(gem::fileSelector(U"Save this page as a picture:", WS(dirOf(V.ch.path)), L"*.BMP", def, [this](const std::wstring& p) {
                    std::wstring path = p;
                    if (extOf(path).empty()) path += L".BMP";
                    if (savePageBmp(V.page, path, 150)) note = U"Saved " + fromW(path);
                    else message(3, U"Can't write " + fromW(path));
                }));
                return;
            }
            case C_QUIT:
                askSave([this] {
                    if (V.fromGem) backToGem = true;
                    else A.quit();
                });
                return;
            case C_UNDO:
                if (V.undo.empty()) return;
                V.ch = V.undo.back();
                V.undo.pop_back();
                V.frame = std::min(V.frame, (int)V.ch.frames.size() - 1);
                V.graphic = std::min(V.graphic, (int)V.ch.graphics.size() - 1);
                clampCaret(V.caret);
                V.anchor = V.caret;
                lastEdit = 0;
                changed();
                return;
            case C_CUT: cut(false); return;
            case C_COPY: cut(true); return;
            case C_PASTE: paste(); return;
            case C_SELALL:
                if (V.mode == M_TEXT && art()) {
                    V.anchor = V.caret;
                    V.anchor.para = V.anchor.off = 0;
                    V.caret.para = (int)art()->paras.size() - 1;
                    V.caret.off = art()->paras[V.caret.para].length();
                }
                return;
            case C_FACING: setView(V_FACING); return;
            case C_REDUCED: setView(V_REDUCED); return;
            case C_NORMAL: setView(V_NORMAL); return;
            case C_ENLARGED: setView(V_ENLARGED); return;
            case C_MFRAME: setMode(M_FRAME); return;
            case C_MPARA: setMode(M_PARA); return;
            case C_MTEXT: setMode(M_TEXT); return;
            case C_MGRAPHIC: setMode(M_GRAPHIC); return;
            case C_SIDEBAR:
                V.sidebar = !V.sidebar;
                A.setOpt("vp.sidebar", V.sidebar);
                return;
            case C_RULERS: V.rulers = !V.rulers; return;
            case C_PICTURES: V.pictures = !V.pictures; return;
            case C_GUIDES: V.guides = !V.guides; return;
            case C_GOTO: {
                auto d = std::make_unique<gem::Dialog>();
                d->title = U"GO TO PAGE";
                d->w = 34;
                d->h = 8;
                d->add(gem::label(3, 3, U"Page number:"));
                d->add(gem::entry(1, 17, 3, 6, itou(V.ch.firstPage + V.page), 5));
                d->add(gem::button(10, 8, 5, 8, U"OK", true));
                d->add(gem::button(11, 19, 5, 8, U"Cancel", false, true));
                d->onCommand = [this](gem::Dialog& dd, int id) {
                    if (id != 10) return;
                    int n = (int)num(dd.textOf(1), 1) - V.ch.firstPage;
                    V.page = std::clamp(n, 0, pageCount() - 1);
                    V.sy = 0;
                };
                show(std::move(d));
                return;
            }
            case C_INSPAGE: {
                // a page for frames after the current one: the frames and graphics after it move on
                snapshot();
                for (auto& f : V.ch.frames)
                    if (f.page > V.page) ++f.page;
                for (auto& g : V.ch.graphics)
                    if (g.page > V.page) ++g.page;
                Frame f;
                f.page = V.page + 1;
                f.x = V.ch.sty.marginL;
                f.y = V.ch.sty.marginT;
                f.w = 144;
                f.h = 72;
                V.ch.frames.push_back(f);
                V.page += 1;
                V.frame = (int)V.ch.frames.size() - 1;
                note = U"Page inserted, with an empty frame on it";
                changed();
                return;
            }
            case C_PAGESIZE: pageSizeDialog(); return;
            case C_HEADERS: headersDialog(); return;
            case C_SIZING: sizingDialog(); return;
            case C_MARGINS: marginsDialog(); return;
            case C_RULEBOX:
                if (V.frame >= 0) {
                    snapshot();
                    V.ch.frames[V.frame].border = !V.ch.frames[V.frame].border;
                    changed();
                }
                return;
            case C_ADDFRAME:
                setMode(M_FRAME);
                adding = true;
                note = U"Drag on the page to draw the new frame";
                return;
            case C_REMOVETEXT:
                if (V.frame >= 0) {
                    snapshot();
                    V.ch.frames[V.frame].article.clear();
                    V.ch.frames[V.frame].picture.clear();
                    changed();
                }
                return;
            case C_FONT: fontDialog(); return;
            case C_ALIGN: alignDialog(); return;
            case C_SPACING: spacingDialog(); return;
            case C_BREAKS: breaksDialog(); return;
            case C_RULES: rulesDialog(); return;
            case C_TAGLIST: tagListDialog(); return;
            case C_LINEATTR:
                if (V.graphic >= 0) {
                    auto d = std::make_unique<gem::Dialog>();
                    d->title = U"LINE ATTRIBUTES";
                    d->w = 36;
                    d->h = 8;
                    d->add(gem::label(3, 3, U"Thickness (points):"));
                    d->add(gem::entry(1, 23, 3, 6, U8(fmt(V.ch.graphics[V.graphic].width)), 6));
                    d->add(gem::button(10, 8, 5, 8, U"OK", true));
                    d->add(gem::button(11, 20, 5, 8, U"Cancel", false, true));
                    d->onCommand = [this](gem::Dialog& dd, int id) {
                        if (id != 10 || V.graphic < 0) return;
                        snapshot();
                        V.ch.graphics[V.graphic].width = std::clamp(num(dd.textOf(1), 1), 0.25, 36.0);
                        changed();
                    };
                    show(std::move(d));
                }
                return;
            case C_FILLATTR:
                if (V.graphic >= 0) {
                    snapshot();
                    V.ch.graphics[V.graphic].fill = !V.ch.graphics[V.graphic].fill;
                    note = V.ch.graphics[V.graphic].fill ? U"Filled grey" : U"Hollow";
                    changed();
                }
                return;
        }
    }
    void setView(int v) {
        V.view = v;
        V.sx = V.sy = 0;
        A.setOpt("vp.view", v);
        follow = true;
    }

    // ---------------------------------------------------------------- dialogs
    Tag* curTag() {
        int i = curTagIndex();
        return i < 0 ? nullptr : &V.ch.sty.tags[i];
    }
    std::unique_ptr<gem::Dialog> tagDialog(const std::u32string& title, int w, int h) {
        auto d = std::make_unique<gem::Dialog>();
        d->title = title;
        d->w = w;
        d->h = h;
        Tag* t = curTag();
        d->add(gem::label(3, 2, U"Tag: " + U8(t ? t->name : "")));
        d->add(gem::button(10, w - 22, h - 2, 8, U"OK", true));
        d->add(gem::button(11, w - 12, h - 2, 9, U"Cancel", false, true));
        return d;
    }
    void fontDialog() {
        Tag* t = curTag();
        if (!t) return;
        auto d = tagDialog(U"FONT", 52, 13);
        std::string face = upperA(t->face);
        d->add(gem::label(3, 4, U"Face:"));
        d->add(gem::radio(20, 1, 12, 4, 10, U"Swiss", face == "SWISS"));
        d->add(gem::radio(21, 1, 24, 4, 10, U"Dutch", face == "DUTCH"));
        d->add(gem::radio(22, 1, 36, 4, 11, U"Courier", face == "COURIER"));
        d->add(gem::label(3, 6, U"Size:"));
        d->add(gem::entry(1, 12, 6, 6, U8(fmt(t->size)), 5));
        d->add(gem::label(19, 6, U"points"));
        d->add(gem::label(3, 8, U"Style:"));
        d->add(gem::radio(30, 2, 12, 8, 9, U"Normal", !t->bold && !t->italic));
        d->add(gem::radio(31, 2, 22, 8, 7, U"Bold", t->bold && !t->italic));
        d->add(gem::radio(32, 2, 30, 8, 8, U"Italic", !t->bold && t->italic));
        d->add(gem::radio(33, 2, 39, 8, 10, U"Bold It.", t->bold && t->italic));
        d->add(gem::check(40, 12, 10, 12, U"Underline", t->underline));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            Tag* t = curTag();
            if (id != 10 || !t) return;
            snapshot();
            int f = dd.radio(1);
            if (f == 20) t->face = "Swiss";
            if (f == 21) t->face = "Dutch";
            if (f == 22) t->face = "Courier";
            t->size = std::clamp(num(dd.textOf(1), t->size), 4.0, 144.0);
            int s = dd.radio(2);
            t->bold = s == 31 || s == 33;
            t->italic = s == 32 || s == 33;
            t->underline = dd.isOn(40);
            changed();
        };
        show(std::move(d));
    }
    void alignDialog() {
        Tag* t = curTag();
        if (!t) return;
        auto d = tagDialog(U"ALIGNMENT", 54, 14);
        d->add(gem::label(3, 4, U"Horz. Alignment:"));
        d->add(gem::radio(20, 1, 3, 5, 9, U"Left", t->align == VA_LEFT));
        d->add(gem::radio(21, 1, 13, 5, 10, U"Center", t->align == VA_CENTER));
        d->add(gem::radio(22, 1, 24, 5, 9, U"Right", t->align == VA_RIGHT));
        d->add(gem::radio(23, 1, 34, 5, 13, U"Justified", t->align == VA_JUSTIFY));
        d->add(gem::label(3, 7, U"First line indent:"));
        d->add(gem::entry(1, 24, 7, 7, U8(fmt(t->indent)), 7));
        d->add(gem::label(3, 8, U"Left indent:"));
        d->add(gem::entry(2, 24, 8, 7, U8(fmt(t->left)), 7));
        d->add(gem::label(3, 9, U"Right indent:"));
        d->add(gem::entry(3, 24, 9, 7, U8(fmt(t->right)), 7));
        d->add(gem::label(32, 7, U"points (negative"));
        d->add(gem::label(32, 8, U"first line: hanging)"));
        d->add(gem::check(40, 3, 11, 14, U"Bullet •", t->bullet));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            Tag* t = curTag();
            if (id != 10 || !t) return;
            snapshot();
            int a = dd.radio(1);
            t->align = a == 21 ? VA_CENTER : a == 22 ? VA_RIGHT : a == 23 ? VA_JUSTIFY : VA_LEFT;
            t->indent = num(dd.textOf(1), t->indent);
            t->left = std::max(0.0, num(dd.textOf(2), t->left));
            t->right = std::max(0.0, num(dd.textOf(3), t->right));
            t->bullet = dd.isOn(40);
            changed();
        };
        show(std::move(d));
    }
    void spacingDialog() {
        Tag* t = curTag();
        if (!t) return;
        auto d = tagDialog(U"SPACING", 46, 12);
        d->add(gem::label(3, 4, U"Above:"));
        d->add(gem::entry(1, 20, 4, 7, U8(fmt(t->above)), 7));
        d->add(gem::label(3, 5, U"Below:"));
        d->add(gem::entry(2, 20, 5, 7, U8(fmt(t->below)), 7));
        d->add(gem::label(3, 6, U"Inter-Line:"));
        d->add(gem::entry(3, 20, 6, 7, U8(fmt(t->leading)), 7));
        d->add(gem::label(28, 4, U"points"));
        d->add(gem::label(28, 6, U"0 = automatic"));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            Tag* t = curTag();
            if (id != 10 || !t) return;
            snapshot();
            t->above = std::max(0.0, num(dd.textOf(1), t->above));
            t->below = std::max(0.0, num(dd.textOf(2), t->below));
            t->leading = std::max(0.0, num(dd.textOf(3), t->leading));
            changed();
        };
        show(std::move(d));
    }
    void breaksDialog() {
        Tag* t = curTag();
        if (!t) return;
        auto d = tagDialog(U"BREAKS", 44, 9);
        d->add(gem::check(40, 3, 4, 26, U"Page Break: Before", t->pageBreak));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            Tag* t = curTag();
            if (id != 10 || !t) return;
            snapshot();
            t->pageBreak = dd.isOn(40);
            changed();
        };
        show(std::move(d));
    }
    void rulesDialog() {
        Tag* t = curTag();
        if (!t) return;
        auto d = tagDialog(U"RULING LINES", 44, 10);
        d->add(gem::check(40, 3, 4, 20, U"Ruling Line Above", t->ruleAbove));
        d->add(gem::check(41, 3, 6, 20, U"Ruling Line Below", t->ruleBelow));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            Tag* t = curTag();
            if (id != 10 || !t) return;
            snapshot();
            t->ruleAbove = dd.isOn(40);
            t->ruleBelow = dd.isOn(41);
            changed();
        };
        show(std::move(d));
    }
    std::vector<std::u32string> tagNames() {
        std::vector<std::u32string> v;
        for (auto& t : V.ch.sty.tags) v.push_back(U8(t.name));
        return v;
    }
    void tagListDialog() {
        auto d = std::make_unique<gem::Dialog>();
        d->title = U"UPDATE TAG LIST";
        d->w = 50;
        d->h = 17;
        d->add(gem::list(1, 3, 3, 26, 10, tagNames(), std::max(0, curTagIndex())));
        d->add(gem::label(32, 3, U"New name:"));
        d->add(gem::entry(2, 32, 4, 16, U"", 30));
        d->add(gem::button(20, 32, 6, 15, U"Add New Tag"));
        d->add(gem::button(21, 32, 8, 15, U"Rename Tag"));
        d->add(gem::button(22, 32, 10, 15, U"Remove Tag"));
        d->add(gem::button(10, 32, 14, 15, U"Done", true));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            gem::Ctl* l = dd.byId(1);
            int sel = l ? l->sel : -1;
            StyleSheet& s = V.ch.sty;
            std::string nm = toUtf8(dd.textOf(2));
            if (id == 20 || id == 21) {
                dd.done = false;
                if (nm.empty() || s.find(nm) >= 0) {
                    note = nm.empty() ? U"Type a name first" : U"There's a tag of that name";
                    return;
                }
                snapshot();
                if (id == 20) {
                    Tag t = sel >= 0 && sel < (int)s.tags.size() ? s.tags[sel] : Tag();
                    t.name = nm;
                    s.tags.push_back(t);
                } else if (sel >= 0 && sel < (int)s.tags.size()) {
                    if (s.tags[sel].name == "Body Text") {
                        note = U"Body Text keeps its name";
                        return;
                    }
                    std::string old = s.tags[sel].name;
                    s.tags[sel].name = nm;
                    for (auto& a : V.ch.articles)
                        for (auto& pp : a.paras)
                            if (upperA(pp.tag) == upperA(old)) pp.tag = nm, a.dirty = true;
                }
                changed();
                if (l) l->items = tagNames();
                dd.setText(2, U"");
            } else if (id == 22) {
                dd.done = false;
                if (sel < 0 || sel >= (int)s.tags.size() || s.tags[sel].name == "Body Text") {
                    note = U"Body Text can't be removed";
                    return;
                }
                snapshot();
                std::string old = s.tags[sel].name;
                s.tags.erase(s.tags.begin() + sel);
                for (auto& a : V.ch.articles)
                    for (auto& pp : a.paras)
                        if (upperA(pp.tag) == upperA(old)) pp.tag = "Body Text", a.dirty = true;
                changed();
                if (l) {
                    l->items = tagNames();
                    l->sel = std::min(l->sel, (int)l->items.size() - 1);
                }
            }
        };
        show(std::move(d));
    }
    void sizingDialog() {
        if (V.frame < 0) return;
        Frame& f = V.ch.frames[V.frame];
        auto d = std::make_unique<gem::Dialog>();
        d->title = U"SIZING & SCALING";
        d->w = 46;
        d->h = 14;
        d->add(gem::check(40, 3, 3, 24, U"Flow Text Around", f.runaround));
        d->add(gem::label(3, 5, U"Upper Left X:"));
        d->add(gem::entry(1, 18, 5, 8, inches(f.x), 8));
        d->add(gem::label(3, 6, U"Upper Left Y:"));
        d->add(gem::entry(2, 18, 6, 8, inches(f.y), 8));
        d->add(gem::label(3, 7, U"Frame Width:"));
        d->add(gem::entry(3, 18, 7, 8, inches(f.w), 8));
        d->add(gem::label(3, 8, U"Frame Height:"));
        d->add(gem::entry(4, 18, 8, 8, inches(f.h), 8));
        d->add(gem::label(27, 5, U"inches"));
        d->add(gem::label(3, 10, U"Text padding:"));
        d->add(gem::entry(5, 18, 10, 8, U8(fmt(f.pad)), 8));
        d->add(gem::label(27, 10, U"points"));
        d->add(gem::button(10, 24, 12, 8, U"OK", true));
        d->add(gem::button(11, 34, 12, 9, U"Cancel", false, true));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            if (id != 10 || V.frame < 0) return;
            snapshot();
            Frame& f = V.ch.frames[V.frame];
            f.runaround = dd.isOn(40);
            f.x = num(dd.textOf(1), f.x / 72) * 72;
            f.y = num(dd.textOf(2), f.y / 72) * 72;
            f.w = std::max(6.0, num(dd.textOf(3), f.w / 72) * 72);
            f.h = std::max(6.0, num(dd.textOf(4), f.h / 72) * 72);
            f.pad = std::clamp(num(dd.textOf(5), f.pad), 0.0, 72.0);
            changed();
        };
        show(std::move(d));
    }
    void marginsDialog() {
        auto d = std::make_unique<gem::Dialog>();
        if (V.frame >= 0) {
            Frame& f = V.ch.frames[V.frame];
            d->title = U"MARGINS & COLUMNS";
            d->w = 44;
            d->h = 9;
            d->add(gem::label(3, 3, U"Frame text margins:"));
            d->add(gem::entry(1, 24, 3, 7, U8(fmt(f.pad)), 7));
            d->add(gem::label(32, 3, U"points"));
            d->add(gem::label(3, 5, U"(The base page has columns: click"));
            d->add(gem::label(3, 6, U" the page outside frames first.)"));
            d->add(gem::button(10, 22, 7, 8, U"OK", true));
            d->add(gem::button(11, 32, 7, 9, U"Cancel", false, true));
            d->onCommand = [this](gem::Dialog& dd, int id) {
                if (id != 10 || V.frame < 0) return;
                snapshot();
                V.ch.frames[V.frame].pad = std::clamp(num(dd.textOf(1), 6), 0.0, 72.0);
                changed();
            };
            show(std::move(d));
            return;
        }
        StyleSheet& s = V.ch.sty;
        d->title = U"MARGINS & COLUMNS - BASE PAGE";
        d->w = 46;
        d->h = 15;
        d->add(gem::label(3, 3, U"# of Columns:"));
        d->add(gem::entry(1, 20, 3, 4, itou(s.columns), 1));
        d->add(gem::label(3, 4, U"Gutters:"));
        d->add(gem::entry(2, 20, 4, 8, inches(s.gutter), 8));
        d->add(gem::label(3, 6, U"Top Margin:"));
        d->add(gem::entry(3, 20, 6, 8, inches(s.marginT), 8));
        d->add(gem::label(3, 7, U"Bottom Margin:"));
        d->add(gem::entry(4, 20, 7, 8, inches(s.marginB), 8));
        d->add(gem::label(3, 8, U"Left Margin:"));
        d->add(gem::entry(5, 20, 8, 8, inches(s.marginL), 8));
        d->add(gem::label(3, 9, U"Right Margin:"));
        d->add(gem::entry(6, 20, 9, 8, inches(s.marginR), 8));
        d->add(gem::label(29, 4, U"inches"));
        d->add(gem::button(10, 24, 12, 8, U"OK", true));
        d->add(gem::button(11, 34, 12, 9, U"Cancel", false, true));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            if (id != 10) return;
            snapshot();
            StyleSheet& s = V.ch.sty;
            s.columns = std::clamp((int)num(dd.textOf(1), s.columns), 1, 8);
            s.gutter = std::clamp(num(dd.textOf(2), s.gutter / 72) * 72, 0.0, 144.0);
            s.marginT = std::clamp(num(dd.textOf(3), s.marginT / 72) * 72, 0.0, s.pageH / 3);
            s.marginB = std::clamp(num(dd.textOf(4), s.marginB / 72) * 72, 0.0, s.pageH / 3);
            s.marginL = std::clamp(num(dd.textOf(5), s.marginL / 72) * 72, 0.0, s.pageW / 3);
            s.marginR = std::clamp(num(dd.textOf(6), s.marginR / 72) * 72, 0.0, s.pageW / 3);
            changed();
        };
        show(std::move(d));
    }
    void pageSizeDialog() {
        StyleSheet& s = V.ch.sty;
        auto d = std::make_unique<gem::Dialog>();
        d->title = U"PAGE SIZE & LAYOUT";
        d->w = 52;
        d->h = 11;
        bool land = s.pageW > s.pageH;
        double a = std::min(s.pageW, s.pageH), b = std::max(s.pageW, s.pageH);
        auto is = [&](double w, double h) { return std::fabs(a - w) < 2 && std::fabs(b - h) < 2; };
        d->add(gem::label(3, 3, U"Orientation:"));
        d->add(gem::radio(20, 1, 17, 3, 10, U"Portrait", !land));
        d->add(gem::radio(21, 1, 29, 3, 11, U"Landscape", land));
        d->add(gem::label(3, 5, U"Paper Type:"));
        d->add(gem::radio(30, 2, 17, 5, 8, U"Letter", is(612, 792)));
        d->add(gem::radio(31, 2, 27, 5, 7, U"Legal", is(612, 1008)));
        d->add(gem::radio(32, 2, 36, 5, 5, U"A4", is(595, 842)));
        d->add(gem::radio(33, 2, 43, 5, 7, U"Ledger", is(792, 1224)));
        d->add(gem::button(10, 30, 8, 8, U"OK", true));
        d->add(gem::button(11, 40, 8, 9, U"Cancel", false, true));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            if (id != 10) return;
            snapshot();
            StyleSheet& s = V.ch.sty;
            int p = dd.radio(2);
            double w = 612, h = 792;
            if (p == 31) h = 1008;
            if (p == 32) w = 595, h = 842;
            if (p == 33) w = 792, h = 1224;
            if (p == 0) w = std::min(s.pageW, s.pageH), h = std::max(s.pageW, s.pageH);
            if (dd.radio(1) == 21) std::swap(w, h);
            s.pageW = w;
            s.pageH = h;
            changed();
        };
        show(std::move(d));
    }
    void headersDialog() {
        Chapter& c = V.ch;
        auto d = std::make_unique<gem::Dialog>();
        d->title = U"HEADERS & FOOTERS";
        d->w = 56;
        d->h = 18;
        d->add(gem::check(40, 3, 3, 12, U"Header On", c.headers));
        d->add(gem::label(3, 5, U"Left:"));
        d->add(gem::entry(1, 12, 5, 40, U8(c.header[0]), 60));
        d->add(gem::label(3, 6, U"Center:"));
        d->add(gem::entry(2, 12, 6, 40, U8(c.header[1]), 60));
        d->add(gem::label(3, 7, U"Right:"));
        d->add(gem::entry(3, 12, 7, 40, U8(c.header[2]), 60));
        d->add(gem::check(41, 3, 9, 12, U"Footer On", c.footers));
        d->add(gem::label(3, 11, U"Left:"));
        d->add(gem::entry(4, 12, 11, 40, U8(c.footer[0]), 60));
        d->add(gem::label(3, 12, U"Center:"));
        d->add(gem::entry(5, 12, 12, 40, U8(c.footer[1]), 60));
        d->add(gem::label(3, 13, U"Right:"));
        d->add(gem::entry(6, 12, 13, 40, U8(c.footer[2]), 60));
        d->add(gem::label(3, 15, U"[P#] = page number.  First page:"));
        d->add(gem::entry(7, 37, 15, 5, itou(c.firstPage), 4));
        d->add(gem::button(10, 44, 15, 9, U"OK", true));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            if (id != 10) return;
            snapshot();
            Chapter& c = V.ch;
            c.headers = dd.isOn(40);
            c.footers = dd.isOn(41);
            for (int i = 0; i < 3; ++i) {
                c.header[i] = toUtf8(dd.textOf(1 + i));
                c.footer[i] = toUtf8(dd.textOf(4 + i));
            }
            c.firstPage = std::max(1, (int)num(dd.textOf(7), 1));
            changed();
        };
        show(std::move(d));
    }

    // ---------------------------------------------------------------- loading files
    void loadDialog() {
        auto d = std::make_unique<gem::Dialog>();
        d->title = U"LOAD TEXT/PICTURE";
        d->w = 50;
        d->h = 12;
        d->add(gem::label(3, 3, U"Type of File:"));
        d->add(gem::radio(20, 1, 18, 3, 8, U"Text", true));
        d->add(gem::radio(21, 1, 28, 3, 11, U"Picture", false));
        std::u32string dest = V.frame >= 0 ? U"the selected frame" : U"the base page (or select a frame first)";
        d->add(gem::label(3, 5, U"Goes into: " + dest));
        d->add(gem::label(3, 7, U"Text: Ventura .TXT, or a document of any word"));
        d->add(gem::label(3, 8, U"processor RetroWrite reads. Pictures: BMP PNG JPG GIF"));
        d->add(gem::button(10, 28, 10, 8, U"OK", true));
        d->add(gem::button(11, 38, 10, 9, U"Cancel", false, true));
        d->onCommand = [this](gem::Dialog& dd, int id) {
            if (id != 10) return;
            bool pic = dd.radio(1) == 21;
            show(gem::fileSelector(pic ? U"Load a picture:" : U"Load a text file:", V.lastDir, pic ? L"*.*" : L"*.*", L"",
                                   [this, pic](const std::wstring& p) {
                                       V.lastDir = WS(dirOf(NS(p)));
                                       if (pic) loadPictureFile(p);
                                       else loadTextFile(p);
                                   }));
        };
        show(std::move(d));
    }
    void loadPictureFile(const std::wstring& p) {
        Picture test;
        if (!loadPicture(p, test)) {
            message(3, U"That picture can't be read.\n(BMP, PNG, JPEG, GIF and TIFF files work.)");
            return;
        }
        snapshot();
        pics[NS(p)] = test;
        if (V.frame >= 0) {
            Frame& f = V.ch.frames[V.frame];
            f.picture = NS(p);
            f.article.clear();
        } else {
            Frame f;
            f.page = V.page;
            f.w = 216;
            f.h = std::round(216.0 * test.h / std::max(1, test.w));
            f.x = (V.ch.sty.pageW - f.w) / 2;
            f.y = V.ch.sty.marginT;
            f.picture = NS(p);
            V.ch.frames.push_back(f);
            V.frame = (int)V.ch.frames.size() - 1;
        }
        changed();
    }
    void loadTextFile(const std::wstring& p) {
        std::string path = NS(p);
        std::string name = upperA(baseName(path));
        std::wstring ext = extOf(p);
        std::vector<vp::Para> paras;
        std::string savePath = path;
        if (ext == L".txt") {
            std::string data;
            if (!readFile(path, data)) {
                message(3, U"Can't read " + fromW(p));
                return;
            }
            paras = vp::parseText(data);
        } else {
            // a word processor's file: through RetroWrite's own readers, kept as a Ventura .TXT
            Document doc;
            std::wstring err;
            if (!loadDocument(p, doc, err)) {
                message(3, U"That file can't be read.\n" + fromW(err));
                return;
            }
            for (auto& dp : doc.paras) {
                vp::Para np;
                const StyleDef* sd = dp.style < doc.styles.size() ? &doc.styles[dp.style] : nullptr;
                if (sd && sd->level == 1) np.tag = "Headline";
                else if (sd && sd->level >= 2) np.tag = "Subhead";
                Run cur;
                for (const Ch& chr : dp.t) {
                    if (isSpecialChar(chr.c)) continue;
                    bool b = chr.a & A_BOLD, it = chr.a & A_ITALIC, u = chr.a & A_UNDER;
                    if (b != cur.bold || it != cur.italic || u != cur.underline) {
                        if (!cur.text.empty()) np.runs.push_back(cur);
                        cur = Run();
                        cur.bold = b;
                        cur.italic = it;
                        cur.underline = u;
                    }
                    cur.text += chr.c == U'\t' ? U' ' : (char32_t)chr.c;
                }
                if (!cur.text.empty()) np.runs.push_back(cur);
                np.normalize();
                paras.push_back(np);
            }
            name = name.substr(0, name.rfind('.')) + ".TXT";
            savePath = dirOf(V.ch.path) + "\\" + name;
        }
        if (paras.empty()) paras.push_back(vp::Para());
        snapshot();
        Article& a = V.ch.addArticle(name, savePath);
        a.paras = paras;
        a.path = savePath;
        a.dirty = savePath != path;
        if (V.frame >= 0) {
            Frame& f = V.ch.frames[V.frame];
            f.article = name;
            f.picture.clear();
        } else {
            V.ch.main = name;
        }
        V.caret = Caret();
        V.caret.art = V.ch.articleIndex(name);
        V.anchor = V.caret;
        note = U"Loaded " + U8(name) + U" (" + itou((long long)paras.size()) + U" paragraphs)";
        changed();
    }

    // ---------------------------------------------------------------- a page as a picture (24-bit BMP)
    bool savePageBmp(int pg, const std::wstring& path, double dpi) {
        const StyleSheet& s = V.ch.sty;
        double kk = dpi / 72.0;
        int pw = (int)(s.pageW * kk), ph = (int)(s.pageH * kk);
        GdiCanvas gc;
        gc.resize(pw, ph, 1.0);
        drawPage(gc, pg, 0, 0, kk, true);
        const uint32_t* px = gc.bits();
        int stride = (pw * 3 + 3) & ~3;
        std::string data;
        BITMAPFILEHEADER fh{};
        BITMAPINFOHEADER ih{};
        ih.biSize = sizeof ih;
        ih.biWidth = pw;
        ih.biHeight = ph;
        ih.biPlanes = 1;
        ih.biBitCount = 24;
        ih.biSizeImage = (DWORD)(stride * ph);
        ih.biXPelsPerMeter = ih.biYPelsPerMeter = (LONG)(dpi / 0.0254);
        fh.bfType = 0x4D42;
        fh.bfOffBits = sizeof fh + sizeof ih;
        fh.bfSize = fh.bfOffBits + ih.biSizeImage;
        data.append((const char*)&fh, sizeof fh);
        data.append((const char*)&ih, sizeof ih);
        std::string row(stride, '\0');
        for (int y = ph - 1; y >= 0; --y) {
            for (int x = 0; x < pw; ++x) {
                uint32_t c = px[(size_t)y * pw + x];
                row[x * 3] = (char)(c & 255);
                row[x * 3 + 1] = (char)((c >> 8) & 255);
                row[x * 3 + 2] = (char)((c >> 16) & 255);
            }
            data += row;
        }
        return writeFile(NS(path), data);
    }

    // ---------------------------------------------------------------- printing
    void printPages() {
        PRINTDLGW pd{};
        pd.lStructSize = sizeof pd;
        pd.hwndOwner = (HWND)A.hwnd;
        pd.Flags = PD_RETURNDC | PD_NOSELECTION;
        pd.nMinPage = 1;
        pd.nMaxPage = (WORD)pageCount();
        pd.nFromPage = 1;
        pd.nToPage = (WORD)pageCount();
        pd.nCopies = 1;
        if (!PrintDlgW(&pd)) {
            if (CommDlgExtendedError()) message(3, U"There's no printer to print on.");
            return;
        }
        HDC dc = pd.hDC;
        int from = 0, to = pageCount() - 1;
        if (pd.Flags & PD_PAGENUMS) {
            from = std::max(0, (int)pd.nFromPage - 1);
            to = std::min(pageCount() - 1, (int)pd.nToPage - 1);
        }
        int dpiX = GetDeviceCaps(dc, LOGPIXELSX), dpiY = GetDeviceCaps(dc, LOGPIXELSY);
        int offX = GetDeviceCaps(dc, PHYSICALOFFSETX), offY = GetDeviceCaps(dc, PHYSICALOFFSETY);
        DOCINFOW di{};
        di.cbSize = sizeof di;
        std::wstring docName = WS(baseName(V.ch.path));
        di.lpszDocName = docName.c_str();
        bool ok = StartDocW(dc, &di) > 0;
        const StyleSheet& s = V.ch.sty;
        const double dpi = 200;   // the pages are set at 200 dots an inch and sent as pictures
        for (int pg = from; ok && pg <= to; ++pg) {
            if (StartPage(dc) <= 0) {
                ok = false;
                break;
            }
            GdiCanvas gc;
            double kk = dpi / 72.0;
            int pw = (int)(s.pageW * kk), ph = (int)(s.pageH * kk);
            gc.resize(pw, ph, 1.0);
            drawPage(gc, pg, 0, 0, kk, true);
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = pw;
            bi.bmiHeader.biHeight = -ph;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            int dw = (int)(s.pageW / 72.0 * dpiX), dh = (int)(s.pageH / 72.0 * dpiY);
            StretchDIBits(dc, -offX, -offY, dw, dh, 0, 0, pw, ph, gc.bits(), &bi, DIB_RGB_COLORS, SRCCOPY);
            if (EndPage(dc) <= 0) ok = false;
        }
        if (ok) EndDoc(dc);
        else AbortDoc(dc);
        DeleteDC(dc);
        if (pd.hDevMode) GlobalFree(pd.hDevMode);
        if (pd.hDevNames) GlobalFree(pd.hDevNames);
        note = ok ? U"Printed " + itou(to - from + 1) + U" page(s)" : U"Printing failed";
    }
};

}  // namespace

void venturaOpenChapter(const std::wstring& path) {
    gPendingChapter = path;
    ST().fromGem = true;
}


Theme* makeVenturaTheme(App& a) { return new VenturaTheme(a); }
