// vp.h - the desktop-publishing model behind the Ventura Publisher look (no UI).
//
// A chapter (.CHP) puts text files (articles) and pictures into frames on pages; a style sheet
// (.STY) holds the page layout (size, margins, columns) and the paragraph tags (font, size,
// alignment, spacing, indents, rules, breaks). The main article flows through the columns of the
// base page, page after page, around the frames that sit on it; a frame can hold an article of
// its own (a sidebar) or a picture. Graphics (lines, boxes, circles) sit on a page.
//
// Text files are Ventura's own: plain text with "@TAG NAME = " starting a paragraph, a blank line
// between paragraphs, and <B> bold, <I> italic, <U> underline, <BI> bold italic, <D> back to
// normal ("<<" is a literal "<"). Chapters and style sheets are kept as readable text files of
// this program's own design (Ventura's own were binary).
//
// Layout works in points (1/72 inch) through a Metrics interface, so it is the same at any zoom
// and testable without a screen.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace vp {

enum Align { VA_LEFT = 0, VA_CENTER, VA_RIGHT, VA_JUSTIFY };
const char* alignName(int a);

struct Tag {
    std::string name = "Body Text";
    std::string face = "Dutch";   // Dutch (Times), Swiss (Helvetica), Courier
    double size = 12;             // points
    bool bold = false, italic = false, underline = false;
    int align = VA_LEFT;
    double above = 0, below = 6;  // points
    double leading = 0;           // line to line, points; 0 = 1.2 x size
    double indent = 0;            // first line (negative: hanging)
    double left = 0, right = 0;   // indents
    bool pageBreak = false;       // starts a new page
    bool ruleAbove = false, ruleBelow = false;
    bool bullet = false;
    double lineHeight() const { return leading > 0 ? leading : size * 1.2; }
};

struct StyleSheet {
    std::string name = "DEFAULT";
    double pageW = 612, pageH = 792;                          // US Letter
    double marginL = 72, marginR = 72, marginT = 72, marginB = 72;
    int columns = 1;
    double gutter = 18;
    std::vector<Tag> tags;
    int find(const std::string& name) const;                  // case-insensitive, -1
    const Tag& tag(const std::string& name) const;            // Body Text (or the first) if unknown
    static StyleSheet defaults();                             // Body Text, Headline, Subhead, ...
};

struct Run {
    std::u32string text;
    bool bold = false, italic = false, underline = false;
    bool sameStyle(const Run& o) const { return bold == o.bold && italic == o.italic && underline == o.underline; }
};
struct Para {
    std::string tag = "Body Text";
    std::vector<Run> runs;
    std::u32string plain() const;
    int length() const;
    Run styleAt(int off) const;            // the style a character typed at off gets
    void insert(int off, const std::u32string& s, const Run& style);
    void insert(int off, const std::u32string& s);  // takes the style at off
    void erase(int a, int b);
    void setStyle(int a, int b, int what, bool on); // what: 0 bold, 1 italic, 2 underline, 3 plain (on ignored)
    Para split(int off);                   // this keeps [0, off), returns the rest (same tag)
    void append(const Para& o);
    void normalize();                      // merges runs of the same style, drops empty ones
};
struct Article {
    std::string name;      // "STORY.TXT" (also the key)
    std::string path;      // full path; empty = not saved yet
    std::vector<Para> paras;
    bool dirty = false;
};

struct Frame {
    int page = 0;                  // 0-based
    double x = 0, y = 0, w = 144, h = 144;   // points from the page's top-left
    std::string article;           // text in the frame (an article name), or
    std::string picture;           // a picture file (full path)
    bool runaround = true;         // body text flows around it
    bool border = false;
    double pad = 6;                // text inside a frame keeps this far from its edge
};
struct Graphic {
    enum Kind { LINE, BOX, CIRCLE } kind = BOX;
    int page = 0;
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    double width = 1;              // line thickness in points
    bool fill = false;             // boxes and circles: filled grey
};

struct Chapter {
    std::string path;              // .CHP
    std::string styPath;           // .STY
    StyleSheet sty;
    std::vector<Article> articles;
    std::string main;              // the article on the base pages ("" = none)
    std::vector<Frame> frames;
    std::vector<Graphic> graphics;
    std::string header[3], footer[3];   // left, centre, right; [P#] is the page number
    bool headers = false, footers = false;
    int firstPage = 1;
    bool dirty = false;

    Article* article(const std::string& name);
    int articleIndex(const std::string& name) const;
    Article& addArticle(const std::string& name, const std::string& path);
};

// ---- files
// Ventura text: @TAG = paragraphs, <B> <I> <U> <BI> <D> codes. Paragraphs without @ get Body Text.
std::vector<Para> parseText(const std::string& utf8);
std::string writeText(const std::vector<Para>& paras);
bool loadArticle(Article& a, const std::string& path, std::string& err);
bool saveArticle(const Article& a, const std::string& path, std::string& err);
std::string writeStyle(const StyleSheet& s);
bool parseStyle(const std::string& text, StyleSheet& s, std::string& err);
// the chapter; text files and the style sheet are named relative to the chapter's folder
std::string writeChapter(const Chapter& c);
bool parseChapter(const std::string& text, const std::string& dir, Chapter& c, std::string& err);
bool readFile(const std::string& path, std::string& out);
bool writeFile(const std::string& path, const std::string& data);
std::string dirOf(const std::string& path);
std::string baseName(const std::string& path);
std::string relPath(const std::string& path, const std::string& dir);

// ---- layout
struct FontKey {
    std::string face;
    double size = 12;
    bool bold = false, italic = false;
    bool operator<(const FontKey& o) const;
};
class Metrics {
public:
    virtual ~Metrics() {}
    virtual double width(const FontKey& f, const std::u32string& s) = 0;   // points
    virtual double ascent(const FontKey& f) = 0;                           // points
};
// words measured once per font
class MeasureCache {
public:
    explicit MeasureCache(Metrics& m) : M(m) {}
    double width(const FontKey& f, const std::u32string& s);
    double ascent(const FontKey& f);
    void clear() { w.clear(); }
    Metrics& M;

private:
    std::map<FontKey, std::map<std::u32string, double>> w;
};

struct Piece {
    double x = 0;                  // from the page's left, points
    std::u32string text;
    FontKey font;
    bool underline = false;
    int a = 0, b = 0;              // character offsets in the paragraph
};
struct Line {
    int article = -1, para = -1;   // index into Chapter::articles / its paras
    double x = 0, y = 0, w = 0;    // the space the line had (points, page coordinates); y = top
    double height = 0, baseline = 0;  // baseline from y
    int a = 0, b = 0;              // character range
    bool first = false, last = false; // of the paragraph
    int frame = -1;                // -1: the base page, else the frame holding it
    std::vector<Piece> pieces;
};
struct Rule {                      // ruling lines above / below paragraphs
    double x1, x2, y;
};
struct PageLayout {
    std::vector<Line> lines;
    std::vector<Rule> rules;
    std::u32string header[3], footer[3];
};
struct Layout {
    std::vector<PageLayout> pages;
    std::vector<int> overflow;     // frames whose text didn't fit
    bool mainOverflow = false;     // never: pages are added as needed (kept for symmetry)
};
Layout layout(const Chapter& c, MeasureCache& mc, int maxPages = 999);
std::vector<std::pair<double, double>> columnsOf(const StyleSheet& s);   // x, width of each column
// caret support: the x of a character offset on a line, and the offset nearest an x
double xOf(const Line& l, int off, MeasureCache& mc);
int offsetAt(const Line& l, double x, MeasureCache& mc);
std::u32string pageNumberText(const std::string& tmpl, int page);   // "[P#]" -> 12

}  // namespace vp
