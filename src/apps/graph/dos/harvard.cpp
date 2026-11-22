// harvard.cpp - Harvard Graphics (Software Publishing Corporation, 1986), the DOS presentation
// graphics program: a numbered Main Menu, chart data-entry screens, F2 to draw the chart, and a
// slide show of the presentation's charts.
//
// This look keeps its own document - a presentation of charts (title, bullet list, bar, line,
// pie) saved as a plain-text .HGP file - instead of the word processor's documents. Charts are
// drawn on the text screen with half-block characters (two pixels per character cell), in the
// spirit of the program's CGA/EGA previews. Import/Export reads chart data from .CSV files and
// copies a presentation's text into a new document for the word-processing looks.
#include <windows.h>
#include <cmath>
#include <cstdio>
#include "look.h"

using namespace look;

namespace {

enum ChartType { CT_TITLE = 0, CT_BULLET, CT_BAR, CT_LINE, CT_PIE, CT_COUNT };
const char* kTypeName[] = {"Title", "Bullet", "Bar", "Line", "Pie"};
const int kSeries = 4, kRows = 16, kBullets = 10;
const double kPi = 3.14159265358979323846;

struct Row {
    std::u32string label;
    std::u32string v[kSeries];  // as typed; parsed when drawn
};
struct Chart {
    int type = CT_BULLET;
    std::u32string title, subtitle, footnote, xtitle, ytitle;
    std::u32string series[kSeries] = {U"Series 1", U"Series 2", U"Series 3", U"Series 4"};
    std::vector<Row> rows;
    std::vector<std::u32string> lines;  // title chart: 3 lines; bullet: up to kBullets
    bool stacked = false;
    Chart() {
        rows.resize(kRows);
        lines.resize(kBullets);
    }
};

// chart colours (VGA), Harvard Graphics' bright palette on black
const uint8_t kColor[] = {LIGHTCYAN, YELLOW, LIGHTRED, LIGHTGREEN, LIGHTMAGENTA, LIGHTBLUE, WHITE, BROWN};

bool parseNum(const std::u32string& s, double& v) {
    std::string a;
    for (char32_t c : s)
        if (c != U',' && c != U'$' && c != U' ' && c != U'%') a += (char)c;
    if (a.empty()) return false;
    char* end = nullptr;
    v = std::strtod(a.c_str(), &end);
    return end && *end == 0;
}

std::u32string fmtNum(double v) {
    char b[32];
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e12) std::snprintf(b, sizeof b, "%.0f", v);
    else std::snprintf(b, sizeof b, "%.2f", v);
    return U(b);
}

// ---------------------------------------------------------------- half-block canvas
struct Pix {
    int w = 0, h = 0;
    std::vector<uint8_t> p;  // colour index; 255 = background
    void init(int W, int H) {
        w = W;
        h = H;
        p.assign((size_t)w * h, 255);
    }
    void set(int x, int y, uint8_t c) {
        if (x >= 0 && y >= 0 && x < w && y < h) p[(size_t)y * w + x] = c;
    }
    void rect(int x0, int y0, int x1, int y1, uint8_t c) {
        if (x0 > x1) std::swap(x0, x1);
        if (y0 > y1) std::swap(y0, y1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) set(x, y, c);
    }
    void line(int x0, int y0, int x1, int y1, uint8_t c) {
        int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
        for (;;) {
            set(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * e;
            if (e2 >= dy) {
                e += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                e += dx;
                y0 += sy;
            }
        }
    }
    // to the screen: cell (x, y) shows pixel rows 2y and 2y+1
    void blit(Screen& s, int sx, int sy, uint8_t bg) {
        for (int cy = 0; cy * 2 < h; ++cy)
            for (int cx = 0; cx < w; ++cx) {
                uint8_t a = p[(size_t)(cy * 2) * w + cx];
                uint8_t b = cy * 2 + 1 < h ? p[(size_t)(cy * 2 + 1) * w + cx] : 255;
                uint8_t fa = a == 255 ? bg : a, fb = b == 255 ? bg : b;
                if (a == 255 && b == 255) continue;
                if (fa == fb) s.put(sx + cx, sy + cy, 0x2588, AT(fa, bg));
                else s.put(sx + cx, sy + cy, 0x2580, (uint8_t)(((fb & 15) << 4) | fa));
            }
    }
};

class HarvardTheme : public LookBase {
public:
    explicit HarvardTheme(App& a) : LookBase(a) {
        charts.push_back(Chart{});
        charts[0].type = CT_TITLE;
        charts[0].lines[0] = U"Harvard Graphics";
        charts[0].lines[1] = U"in RetroWrite";
        charts[0].lines[2] = U"Press 2 to edit this chart, F2 to draw it";
        screen = S_MAIN;
    }
    const wchar_t* name() const override { return L"Harvard Graphics"; }
    bool idle() const override { return pr.type == Prompt::NONE && (screen == S_MAIN || screen == S_EDIT); }

    bool requestClose() override {
        pr = Prompt{};
        if (dirty) {
            askKey(U("Save the changes to the presentation? (Y/N, Esc cancels) "), [this](char32_t c) {
                if (c == U'Y') savePres([this]() { exitCheck(); });
                else if (c == U'N') {
                    dirty = false;
                    exitCheck();
                }
            });
            return false;
        }
        exitCheck();
        return false;
    }

    // ================================================================== drawing
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.curOn = false;
        if (screen == S_SHOW && showDelay > 0) {  // timed advance (draw runs with the cursor blink)
            unsigned long long now = GetTickCount64();
            if (!showStart) showStart = now;
            if (now - showStart >= (unsigned long long)showDelay * 1000) {
                showStart = now;
                next(1);
            }
        }
        switch (screen) {
            case S_PREVIEW:
            case S_SHOW:
                drawChart(s, charts[cur]);
                if (screen == S_SHOW)
                    s.text(W - 22, H - 1, U("Chart ") + itou(cur + 1) + U(" of ") + itou((long long)charts.size()), AT(DARKGRAY, BLACK));
                else s.text(1, H - 1, "Press any key to return", AT(DARKGRAY, BLACK));
                return;
            default: break;
        }
        s.clear(cText);
        switch (screen) {
            case S_MAIN: drawMenu(s, "Main Menu", mainItems()); break;
            case S_CREATE: drawMenu(s, "Create New Chart", createItems()); break;
            case S_GETSAVE: drawMenu(s, "Get/Save/Remove", getSaveItems()); break;
            case S_IMPORT: drawMenu(s, "Import/Export", importItems()); break;
            case S_SHOWMENU: drawMenu(s, "Slide Show Menu", showItems()); break;
            case S_SETUP: drawMenu(s, "Setup", setupItems()); break;
            case S_LIST: drawList(s); break;
            case S_EDIT: drawEdit(s); break;
            case S_HELP: drawHelp(s); break;
            default: break;
        }
        drawKeys(s);
        if (pr.type != Prompt::NONE) {
            s.fill(0, H - 2, W, 1, U' ', cText);
            drawPrompt(s, 1, H - 2, cHi, cField, W - 2);
        } else if (!msg.empty()) {
            s.fill(0, H - 2, W, 1, U' ', cText);
            s.text(1, H - 2, fitMsg(msg, W - 2), cHi, W - 2);
        }
    }

    // ================================================================== keys
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (promptKey(k)) return;
        eatChar = false;
        msg.clear();
        if (screen == S_PREVIEW) {
            eatChar = true;
            screen = back;
            return;
        }
        if (screen == S_SHOW) {
            eatChar = true;
            showKey(k);
            return;
        }
        if (screen == S_HELP) {
            eatChar = true;
            screen = back;
            return;
        }
        if (k.vk == FK(1)) {
            eatChar = true;
            back = screen;
            screen = S_HELP;
            return;
        }
        if (k.vk == FK(2) && (screen == S_EDIT || screen == S_MAIN || screen == S_LIST)) {
            eatChar = true;
            if (screen == S_LIST && listSel < (int)charts.size()) cur = listSel;
            back = screen;
            screen = S_PREVIEW;
            return;
        }
        if (screen == S_EDIT) {
            editKey(k);
            return;
        }
        if (screen == S_LIST) {
            listKey(k);
            return;
        }
        menuKey(k);
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (screen == S_EDIT) {
            if (c >= 32) typeChar(c);
            return;
        }
        if (screen == S_LIST || screen == S_PREVIEW || screen == S_SHOW || screen == S_HELP) return;
        if (c >= U'1' && c <= U'9') choose((int)(c - U'0'));
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (screen == S_PREVIEW || screen == S_HELP) {
            screen = back;
            return;
        }
        if (screen == S_SHOW) {
            next(1);
            return;
        }
        if (screen == S_EDIT) {
            for (int i = 0; i < (int)fields.size(); ++i)
                if (y == fields[i].y && x >= fields[i].x && x < fields[i].x + fields[i].w) {
                    fsel = i;
                    fcur = std::min((int)fields[i].v->size(), x - fields[i].x);
                    return;
                }
            return;
        }
        if (screen == S_LIST) {
            int i = y - 4 + listTop;
            if (y >= 4 && i < (int)charts.size()) {
                if (i == listSel || ev == ME_DBL) {
                    cur = i;
                    openEdit();
                } else listSel = i;
            }
            return;
        }
        for (const auto& r : menuRects)
            if (y == r.second && x >= 10 && x < W - 10) {
                choose(r.first);
                return;
            }
    }
    void onWheel(int lines) override {
        if (screen == S_EDIT) {
            moveField(lines > 0 ? 1 : -1, true);
        } else if (screen == S_LIST) {
            listSel = std::clamp(listSel + lines, 0, std::max(0, (int)charts.size() - 1));
        }
    }

private:
    enum Screen_ { S_MAIN, S_CREATE, S_EDIT, S_PREVIEW, S_GETSAVE, S_IMPORT, S_SHOWMENU, S_SHOW, S_SETUP, S_LIST, S_HELP };
    int screen = S_MAIN, back = S_MAIN;
    std::vector<Chart> charts;
    int cur = 0;
    std::wstring path;
    bool dirty = false;
    int sel = 0;
    std::vector<std::pair<int, int>> menuRects;  // item number, row
    int listSel = 0, listTop = 0;
    int listPurpose = 0;  // 0 edit, 1 remove, 2 reorder
    int showDelay = 0;    // seconds between charts in a slide show (0 = by key)
    int showTimer = 0;
    unsigned long long showStart = 0;
    // colours of the text screens
    uint8_t cText = AT(WHITE, BLUE), cHi = AT(YELLOW, BLUE), cDim = AT(LIGHTCYAN, BLUE), cField = AT(BLACK, CYAN),
            cSel = AT(BLUE, LIGHTGRAY), cKey = AT(BLACK, CYAN), cKeyHi = AT(WHITE, CYAN);
    // data-entry form
    struct Field {
        std::u32string* v;
        int x, y, w;
        int row = -1, col = -1;  // table cell
    };
    std::vector<Field> fields;
    int fsel = 0, fcur = 0;

    // ---------------------------------------------------------------- menus
    std::vector<std::string> mainItems() const {
        return {"Create new chart", "Enter/Edit chart", "Draw/Annotate", "Get/Save/Remove", "Import/Export",
                "Produce output", "Slide show menu", "Setup", "Exit"};
    }
    std::vector<std::string> createItems() const {
        return {"Title chart", "Bullet list", "Bar chart", "Line chart", "Pie chart"};
    }
    std::vector<std::string> getSaveItems() const {
        return {"Get presentation", "Save presentation", "Save presentation as", "Remove chart", "Move chart",
                "New presentation"};
    }
    std::vector<std::string> importItems() const {
        return {"Import CSV data into this chart", "Export presentation text to a document"};
    }
    std::vector<std::string> showItems() const {
        return {"Run slide show from the first chart", "Run slide show from this chart", "List charts",
                std::string("Advance: ") + (showDelay ? std::to_string(showDelay) + " seconds" : std::string("by key"))};
    }
    std::vector<std::string> setupItems() const {
        return {std::string("Bar style: ") + (charts[cur].stacked ? "Stacked" : "Clustered"),
                std::string("Screen colours: ") + (cText == AT(WHITE, BLUE) ? "Blue" : "Black")};
    }
    void drawMenu(Screen& s, const char* title, const std::vector<std::string>& items) {
        std::u32string t = U("Harvard Graphics  ") + U(title);
        s.text((W - (int)t.size()) / 2, 2, t, cHi);
        s.fill((W - (int)t.size()) / 2, 3, (int)t.size(), 1, 0x2550, cDim);
        menuRects.clear();
        int n = (int)items.size();
        int iw = 30;
        for (const auto& it : items) iw = std::max(iw, (int)it.size() + 4);
        int x0 = std::max(2, W / 2 - (iw + 4) / 2);
        int y0 = std::max(5, (H - 4 - n * 2) / 2 + 2);
        if (n * 2 + y0 > H - 4) y0 = 5;
        int step = n * 2 + y0 > H - 4 ? 1 : 2;
        sel = std::clamp(sel, 0, n - 1);
        for (int i = 0; i < n; ++i) {
            int y = y0 + i * step;
            std::u32string line = pad(U(items[i].c_str()), iw) + itou(i + 1);
            s.fill(x0 - 1, y, iw + 4, 1, U' ', i == sel ? cSel : cText);
            s.text(x0, y, line, i == sel ? cSel : cText);
            menuRects.push_back({i + 1, y});
        }
        std::u32string info = U("Presentation: ") + (path.empty() ? U("(new)") : fromW(fileNameOf(path))) + (dirty ? U(" *") : U("")) +
                              U("    Chart ") + itou(cur + 1) + U(" of ") + itou((long long)charts.size()) + U(": ") +
                              U(kTypeName[charts[cur].type]) + U("  ") + charts[cur].title;
        s.text(2, H - 4, info, cDim, W - 4);
    }
    static std::u32string pad(std::u32string s, int w) {
        if ((int)s.size() > w) s.resize(w);
        while ((int)s.size() < w) s += U' ';
        return s;
    }
    void drawKeys(Screen& s) {
        int y = H - 1;
        s.fill(0, y, W, 1, U' ', cKey);
        std::vector<std::pair<const char*, const char*>> k;
        if (screen == S_EDIT)
            k = {{"F1", "Help"}, {"F2", "Draw chart"}, {"F7", "Delete row"}, {"F9", "Chart type"}, {"F10", "Continue"}, {"Esc", "Main menu"}};
        else if (screen == S_LIST)
            k = {{"F1", "Help"}, {"F2", "Draw chart"}, {"Enter", "Select"}, {"Esc", "Cancel"}};
        else
            k = {{"F1", "Help"}, {"F2", "Draw chart"}, {screen == S_MAIN ? "9" : "Esc", screen == S_MAIN ? "Exit" : "Main menu"}};
        int x = 1;
        for (auto& p : k) {
            x += s.text(x, y, p.first, cKeyHi);
            x += s.text(x, y, U("-") + U(p.second), cKey) + 3;
        }
    }
    void menuKey(const Key& k) {
        int n = (int)currentItems().size();
        switch (k.vk) {
            case VK_UP: sel = (sel + n - 1) % n; eatChar = true; return;
            case VK_DOWN: sel = (sel + 1) % n; eatChar = true; return;
            case VK_RETURN: eatChar = true; choose(sel + 1); return;
            case VK_ESCAPE:
                eatChar = true;
                if (screen == S_MAIN) say(U("Choose 9 to exit Harvard Graphics."));
                else {
                    screen = S_MAIN;
                    sel = 0;
                }
                return;
            default: break;
        }
    }
    std::vector<std::string> currentItems() const {
        switch (screen) {
            case S_CREATE: return createItems();
            case S_GETSAVE: return getSaveItems();
            case S_IMPORT: return importItems();
            case S_SHOWMENU: return showItems();
            case S_SETUP: return setupItems();
            default: return mainItems();
        }
    }
    void go(int scr) {
        screen = scr;
        sel = 0;
    }
    void choose(int i) {
        switch (screen) {
            case S_MAIN:
                switch (i) {
                    case 1: go(S_CREATE); break;
                    case 2: openEdit(); break;
                    case 3: say(U("Draw/Annotate is not part of this version: use F2 to draw the chart.")); break;
                    case 4: go(S_GETSAVE); break;
                    case 5: go(S_IMPORT); break;
                    case 6:
                        askYN(U("Print the presentation's text (Y/N)? "), [this](bool y) {
                            if (y) exportText(true);
                        });
                        break;
                    case 7: go(S_SHOWMENU); break;
                    case 8: go(S_SETUP); break;
                    case 9:
                        askYN(U("Exit Harvard Graphics (Y/N)? "), [this](bool y) {
                            if (y) requestClose();
                        });
                        break;
                    default: break;
                }
                break;
            case S_CREATE:
                if (i >= 1 && i <= CT_COUNT) {
                    Chart c;
                    c.type = i - 1;
                    if (c.type == CT_PIE) c.series[0] = U"Value";
                    // a new chart goes after the current one (the first new chart replaces an empty start)
                    charts.insert(charts.begin() + cur + 1, c);
                    ++cur;
                    dirty = true;
                    openEdit();
                }
                break;
            case S_GETSAVE:
                switch (i) {
                    case 1: getPres(); break;
                    case 2: savePres(nullptr); break;
                    case 3: savePresAs(nullptr); break;
                    case 4:
                        listPurpose = 1;
                        openList();
                        break;
                    case 5:
                        listPurpose = 2;
                        openList();
                        break;
                    case 6: newPres(); break;
                    default: break;
                }
                break;
            case S_IMPORT:
                if (i == 1) importCsv();
                if (i == 2) exportText(false);
                break;
            case S_SHOWMENU:
                if (i == 1 || i == 2) {
                    if (i == 1) cur = 0;
                    screen = S_SHOW;
                    showTimer = 0;
                }
                if (i == 3) {
                    listPurpose = 0;
                    openList();
                }
                if (i == 4) showDelay = showDelay == 0 ? 3 : showDelay == 3 ? 5 : showDelay == 5 ? 10 : 0;
                break;
            case S_SETUP:
                if (i == 1) {
                    charts[cur].stacked = !charts[cur].stacked;
                    dirty = true;
                }
                if (i == 2) {
                    bool blue = cText == AT(WHITE, BLUE);
                    cText = blue ? AT(LIGHTGRAY, BLACK) : AT(WHITE, BLUE);
                    cHi = blue ? AT(WHITE, BLACK) : AT(YELLOW, BLUE);
                    cDim = blue ? AT(CYAN, BLACK) : AT(LIGHTCYAN, BLUE);
                }
                break;
            default: break;
        }
    }

    // ---------------------------------------------------------------- chart list
    void openList() {
        screen = S_LIST;
        listSel = cur;
        listTop = 0;
    }
    void drawList(Screen& s) {
        const char* t = listPurpose == 1 ? "Remove Chart" : listPurpose == 2 ? "Move Chart" : "Chart List";
        std::u32string title = U("Harvard Graphics  ") + U(t);
        s.text((W - (int)title.size()) / 2, 1, title, cHi);
        s.text(4, 3, "  #  Type     Title", cDim);
        int rows = H - 8;
        if (listSel < listTop) listTop = listSel;
        if (listSel >= listTop + rows) listTop = listSel - rows + 1;
        for (int r = 0; r < rows; ++r) {
            int i = listTop + r;
            if (i >= (int)charts.size()) break;
            std::u32string line = U("  ") + itou(i + 1);
            while (line.size() < 5) line += U' ';
            line += pad(U(kTypeName[charts[i].type]), 9) + charts[i].title;
            s.text(4, 4 + r, pad(line, W - 8), i == listSel ? cSel : cText);
        }
        s.text(4, H - 3,
               listPurpose == 1 ? "Enter removes the chart" : listPurpose == 2 ? "Up/Down with Ctrl moves the chart; Enter when done"
                                                                                : "Enter edits the chart, F2 draws it",
               cDim);
    }
    void listKey(const Key& k) {
        int n = (int)charts.size();
        eatChar = true;
        if (listPurpose == 2 && k.ctrl && (k.vk == VK_UP || k.vk == VK_DOWN)) {
            int to = listSel + (k.vk == VK_UP ? -1 : 1);
            if (to >= 0 && to < n) {
                std::swap(charts[listSel], charts[to]);
                listSel = to;
                cur = to;
                dirty = true;
            }
            return;
        }
        switch (k.vk) {
            case VK_UP: listSel = std::max(0, listSel - 1); return;
            case VK_DOWN: listSel = std::min(n - 1, listSel + 1); return;
            case VK_HOME: listSel = 0; return;
            case VK_END: listSel = n - 1; return;
            case VK_ESCAPE: go(S_MAIN); return;
            case VK_RETURN:
                if (listPurpose == 1) {
                    int i = listSel;
                    askYN(U("Remove chart ") + itou(i + 1) + U(" (Y/N)? "), [this, i](bool y) {
                        if (!y || i >= (int)charts.size()) return;
                        charts.erase(charts.begin() + i);
                        if (charts.empty()) charts.push_back(Chart{});
                        cur = std::min(cur, (int)charts.size() - 1);
                        listSel = std::min(listSel, (int)charts.size() - 1);
                        dirty = true;
                    });
                } else if (listPurpose == 2) go(S_MAIN);
                else {
                    cur = listSel;
                    openEdit();
                }
                return;
            default: break;
        }
    }

    // ---------------------------------------------------------------- data entry
    void openEdit() {
        screen = S_EDIT;
        fsel = 0;
        fcur = 0;
        buildFields();
    }
    void buildFields() {
        fields.clear();
        Chart& c = charts[cur];
        int fw = std::min(56, W - 20);
        auto add = [&](std::u32string* v, int x, int y, int w, int row = -1, int col = -1) { fields.push_back({v, x, y, w, row, col}); };
        if (c.type == CT_TITLE) {
            for (int i = 0; i < 3; ++i) add(&c.lines[i], 18, 5 + i * 2, fw);
            add(&c.footnote, 18, 12, fw);
            return;
        }
        add(&c.title, 14, 3, fw);
        add(&c.subtitle, 14, 4, fw);
        add(&c.footnote, 14, 5, fw);
        if (c.type == CT_BULLET) {
            for (int i = 0; i < kBullets; ++i) add(&c.lines[i], 8, 8 + i, std::min(66, W - 10));
            return;
        }
        int y0 = 7;
        if (c.type != CT_PIE) {
            add(&c.xtitle, 14, 6, 26);
            add(&c.ytitle, 54, 6, std::min(20, W - 56));
            y0 = 8;
        }
        int ns = c.type == CT_PIE ? 1 : kSeries;
        int cw = 12;
        for (int s = 0; s < ns; ++s) add(&c.series[s], 20 + s * (cw + 1), y0, cw, -2, s);
        int rows = std::min(kRows, H - y0 - 5);
        for (int r = 0; r < rows; ++r) {
            add(&c.rows[r].label, 4, y0 + 1 + r, 14, r, -1);
            for (int s = 0; s < ns; ++s) add(&c.rows[r].v[s], 20 + s * (cw + 1), y0 + 1 + r, cw, r, s);
        }
    }
    void drawEdit(Screen& s) {
        buildFields();
        Chart& c = charts[cur];
        std::u32string t = U(kTypeName[c.type]) + U(" Chart") + U("    Chart ") + itou(cur + 1) + U(" of ") + itou((long long)charts.size());
        s.text(2, 1, t, cHi);
        if (c.type == CT_TITLE) {
            s.text(4, 5, "Top line", cDim);
            s.text(4, 7, "Middle line", cDim);
            s.text(4, 9, "Bottom line", cDim);
            s.text(4, 12, "Footnote", cDim);
        } else {
            s.text(2, 3, "Title:", cDim);
            s.text(2, 4, "Subtitle:", cDim);
            s.text(2, 5, "Footnote:", cDim);
            if (c.type == CT_BULLET) {
                for (int i = 0; i < kBullets; ++i) s.put(5, 8 + i, 0x2022, cHi);
            } else {
                int y0 = 7;
                if (c.type != CT_PIE) {
                    s.text(2, 6, "X axis:", cDim);
                    s.text(42, 6, "Y axis:", cDim);
                    y0 = 8;
                }
                s.text(2, y0, c.type == CT_PIE ? "Label" : "X axis", cDim);
                s.text(2, y0 - 1 + (c.type == CT_PIE ? 1 : 0), "", cDim);
            }
        }
        for (int i = 0; i < (int)fields.size(); ++i) {
            const Field& f = fields[i];
            bool on = i == fsel;
            uint8_t a = on ? cField : (f.row == -2 ? cHi : cText);
            s.fill(f.x, f.y, f.w, 1, U' ', a);
            s.text(f.x, f.y, f.v->substr(0, (size_t)f.w), a, f.w);
            if (!on && f.v->empty() && f.row != -2) s.put(f.x, f.y, U'.', cDim);
        }
        if (fsel < (int)fields.size()) {
            const Field& f = fields[fsel];
            s.curX = f.x + std::min(fcur, f.w - 1);
            s.curY = f.y;
            s.curOn = pr.type == Prompt::NONE;
            s.curBlock = false;
        }
    }
    void moveField(int d, bool byRow) {
        int n = (int)fields.size();
        if (!n) return;
        if (byRow && fields[fsel].row >= -2) {
            // up/down in a table keeps the column
            const Field& f = fields[fsel];
            for (int i = 0; i < n; ++i) {
                int j = (fsel + (d > 0 ? i + 1 : n - i - 1)) % n;
                if (fields[j].x == f.x && ((d > 0 && fields[j].y > f.y) || (d < 0 && fields[j].y < f.y))) {
                    // the nearest row in that direction
                    int best = j;
                    for (int k = 0; k < n; ++k)
                        if (fields[k].x == f.x && ((d > 0 && fields[k].y > f.y && fields[k].y < fields[best].y) ||
                                                   (d < 0 && fields[k].y < f.y && fields[k].y > fields[best].y)))
                            best = k;
                    fsel = best;
                    fcur = std::min(fcur, (int)fields[fsel].v->size());
                    return;
                }
            }
            if (fields[fsel].row == -1 && fields[fsel].col == -1) {  // a heading field: plain order
                fsel = (fsel + d + n) % n;
                fcur = (int)fields[fsel].v->size();
            }
            return;
        }
        fsel = (fsel + d + n) % n;
        fcur = (int)fields[fsel].v->size();
    }
    void typeChar(char32_t c) {
        if (fsel >= (int)fields.size()) return;
        Field& f = fields[fsel];
        if ((int)f.v->size() >= 120) return;
        fcur = std::min(fcur, (int)f.v->size());
        f.v->insert(f.v->begin() + fcur, c);
        ++fcur;
        dirty = true;
    }
    void editKey(const Key& k) {
        if (fsel >= (int)fields.size()) fsel = 0;
        Field& f = fields[fsel];
        std::u32string& v = *f.v;
        switch (k.vk) {
            case VK_TAB: eatChar = true; moveField(k.shift ? -1 : 1, false); return;
            case VK_RETURN: eatChar = true; moveField(1, false); return;
            case VK_UP: moveField(-1, true); return;
            case VK_DOWN: moveField(1, true); return;
            case VK_LEFT:
                if (fcur > 0) --fcur;
                else moveField(-1, false);
                return;
            case VK_RIGHT:
                if (fcur < (int)v.size()) ++fcur;
                else {
                    moveField(1, false);
                    fcur = 0;
                }
                return;
            case VK_HOME: fcur = 0; return;
            case VK_END: fcur = (int)v.size(); return;
            case VK_BACK:
                eatChar = true;
                if (fcur > 0 && fcur <= (int)v.size()) {
                    v.erase(--fcur, 1);
                    dirty = true;
                }
                return;
            case VK_DELETE:
                if (k.ctrl) v.clear(), fcur = 0;
                else if (fcur < (int)v.size()) v.erase(fcur, 1);
                dirty = true;
                return;
            case VK_ESCAPE:
            case FK(10): eatChar = true; go(S_MAIN); return;
            case FK(7): {  // delete the table row
                Chart& c = charts[cur];
                if (f.row >= 0) {
                    c.rows.erase(c.rows.begin() + f.row);
                    c.rows.push_back(Row{});
                    dirty = true;
                } else if (c.type == CT_BULLET) {
                    for (int i = 0; i < kBullets; ++i)
                        if (&c.lines[i] == f.v) {
                            c.lines.erase(c.lines.begin() + i);
                            c.lines.push_back(U"");
                            dirty = true;
                            break;
                        }
                }
                return;
            }
            case FK(9): {  // change the chart type (bar / line / pie keep their data)
                Chart& c = charts[cur];
                if (c.type == CT_BAR) c.type = CT_LINE;
                else if (c.type == CT_LINE) c.type = CT_PIE;
                else if (c.type == CT_PIE) c.type = CT_BAR;
                else if (c.type == CT_TITLE) c.type = CT_BULLET;
                else c.type = CT_TITLE;
                fsel = 0;
                fcur = 0;
                dirty = true;
                say(U("Chart type: ") + U(kTypeName[c.type]));
                return;
            }
            default: break;
        }
        if (k.ctrl && k.vk == 'V') {
            eatChar = true;
            std::u32string t = A.clipboardText();
            size_t nl = t.find_first_of(U"\r\n\t");
            if (nl != std::u32string::npos) t.resize(nl);
            for (char32_t c : t) typeChar(c);
        }
    }

    // ---------------------------------------------------------------- drawing charts
    void centred(Screen& s, int y, const std::u32string& t, uint8_t a) {
        if (t.empty()) return;
        int x = std::max(0, (W - (int)t.size()) / 2);
        s.text(x, y, t, a, W);
    }
    void drawChart(Screen& s, const Chart& c) {
        const uint8_t bg = BLACK;
        s.clear(AT(LIGHTGRAY, bg));
        if (c.type == CT_TITLE) {
            int y = H / 2 - 4;
            // the top line large: each letter twice as wide, framed by a rule
            centred(s, y, c.lines[0], AT(WHITE, bg));
            s.fill(W / 2 - 20, y + 1, 40, 1, 0x2550, AT(LIGHTCYAN, bg));
            centred(s, y + 3, c.lines[1], AT(YELLOW, bg));
            centred(s, y + 5, c.lines[2], AT(LIGHTCYAN, bg));
            if (!c.footnote.empty()) s.text(2, H - 3, c.footnote, AT(LIGHTGRAY, bg), W - 4);
            return;
        }
        centred(s, 1, c.title, AT(WHITE, bg));
        centred(s, 2, c.subtitle, AT(YELLOW, bg));
        if (!c.footnote.empty()) s.text(2, H - 3, c.footnote, AT(LIGHTGRAY, bg), W - 4);
        if (c.type == CT_BULLET) {
            int y = 5;
            for (const auto& l : c.lines) {
                if (l.empty()) continue;
                if (y >= H - 4) break;
                s.put(8, y, 0x2022, AT(LIGHTCYAN, bg));
                s.text(10, y, l, AT(WHITE, bg), W - 14);
                y += 2;
            }
            return;
        }
        // the data: rows with a label or a value
        std::vector<int> rows;
        for (int r = 0; r < (int)c.rows.size(); ++r) {
            bool any = !c.rows[r].label.empty();
            for (int k = 0; k < kSeries; ++k) any = any || !c.rows[r].v[k].empty();
            if (any) rows.push_back(r);
        }
        if (rows.empty()) {
            centred(s, H / 2, U("No data: enter it on the chart's data screen (Main Menu, 2)"), AT(LIGHTGRAY, bg));
            return;
        }
        if (c.type == CT_PIE) {
            drawPie(s, c, rows, bg);
            return;
        }
        drawBarLine(s, c, rows, bg);
    }
    int seriesUsed(const Chart& c, const std::vector<int>& rows) const {
        int n = 0;
        for (int k = 0; k < kSeries; ++k)
            for (int r : rows) {
                double v;
                if (parseNum(c.rows[r].v[k], v)) n = k + 1;
            }
        return n;
    }
    void drawBarLine(Screen& s, const Chart& c, const std::vector<int>& rows, uint8_t bg) {
        int ns = std::max(1, seriesUsed(c, rows));
        // value range
        double lo = 0, hi = 0;
        for (int r : rows) {
            double stack = 0;
            for (int k = 0; k < ns; ++k) {
                double v;
                if (!parseNum(c.rows[r].v[k], v)) continue;
                if (c.stacked && c.type == CT_BAR) stack += v;
                else {
                    lo = std::min(lo, v);
                    hi = std::max(hi, v);
                }
            }
            if (c.stacked && c.type == CT_BAR) hi = std::max(hi, stack);
        }
        if (hi <= lo) hi = lo + 1;
        // nice step
        double span = hi - lo, raw = span / 5, mag = std::pow(10.0, std::floor(std::log10(raw)));
        double step = mag;
        for (double m : {1.0, 2.0, 2.5, 5.0, 10.0})
            if (m * mag >= raw) {
                step = m * mag;
                break;
            }
        double top = std::ceil(hi / step) * step, bot = std::floor(lo / step) * step;
        if (top <= bot) top = bot + step;
        // plot area in cells
        int left = 9, right = W - 3, ctop = 4, cbot = H - 6;
        if (!c.ytitle.empty()) left = 11;
        Pix px;
        px.init(W, H * 2);
        auto yOf = [&](double v) { return (int)std::lround((cbot * 2 + 1) - (v - bot) / (top - bot) * ((cbot - ctop) * 2)); };
        // grid and axis labels
        for (double v = bot; v <= top + step / 2; v += step) {
            int py = yOf(v);
            int cy = py / 2;
            std::u32string lab = fmtNum(v);
            s.text(left - 1 - (int)lab.size(), cy, lab, AT(LIGHTGRAY, bg));
            for (int x = left; x <= right; x += 2) px.set(x, py, DARKGRAY);
        }
        px.line(left, ctop * 2, left, cbot * 2 + 1, LIGHTGRAY);
        int zero = yOf(std::max(bot, std::min(top, 0.0)));
        px.line(left, zero, right, zero, LIGHTGRAY);
        int n = (int)rows.size();
        double slot = (double)(right - left - 1) / n;
        for (int i = 0; i < n; ++i) {
            const Row& R = c.rows[rows[i]];
            int x0 = left + 1 + (int)(i * slot), x1 = left + 1 + (int)((i + 1) * slot) - 1;
            // x label
            std::u32string lab = R.label.substr(0, (size_t)std::max(1, x1 - x0));
            s.text(x0 + std::max(0, (x1 - x0 + 1 - (int)lab.size()) / 2), cbot + 1, lab, AT(WHITE, bg));
            if (c.type == CT_BAR) {
                int gap = std::max(1, (x1 - x0 + 1) / 5);
                int bx0 = x0 + gap / 2, bx1 = x1 - gap / 2;
                double stack = 0;
                for (int k = 0; k < ns; ++k) {
                    double v;
                    if (!parseNum(R.v[k], v)) continue;
                    uint8_t col = kColor[k];
                    if (c.stacked) {
                        px.rect(bx0, yOf(stack), bx1, yOf(stack + v), col);
                        stack += v;
                    } else {
                        int bw = std::max(1, (bx1 - bx0 + 1) / ns);
                        int a = bx0 + k * bw;
                        px.rect(a, zero, std::max(a, a + bw - 1 - (bw > 2 ? 1 : 0)), yOf(v), col);
                    }
                }
            }
        }
        if (c.type == CT_LINE) {
            for (int k = 0; k < ns; ++k) {
                int px0 = -1, py0 = 0;
                for (int i = 0; i < n; ++i) {
                    double v;
                    if (!parseNum(c.rows[rows[i]].v[k], v)) {
                        px0 = -1;
                        continue;
                    }
                    int x = left + 1 + (int)((i + 0.5) * slot), y = yOf(v);
                    if (px0 >= 0) px.line(px0, py0, x, y, kColor[k]);
                    px.rect(x - 1, y - 1, x + 1, y + 1, kColor[k]);  // marker
                    px0 = x;
                    py0 = y;
                }
            }
        }
        px.blit(s, 0, 0, bg);
        // titles and the legend over the picture
        centred(s, 1, c.title, AT(WHITE, bg));
        centred(s, 2, c.subtitle, AT(YELLOW, bg));
        if (!c.xtitle.empty()) centred(s, cbot + 2, c.xtitle, AT(LIGHTCYAN, bg));
        if (!c.ytitle.empty())
            for (int i = 0; i < (int)c.ytitle.size() && ctop + i <= cbot; ++i) s.put(1, ctop + i, c.ytitle[i], AT(LIGHTCYAN, bg));
        if (ns > 1 || !c.series[0].empty()) {
            int x = 2, y = H - 4;
            for (int k = 0; k < ns; ++k) {
                s.put(x, y, 0x2588, AT(kColor[k], bg));
                x += 2 + s.text(x + 2, y, c.series[k], AT(LIGHTGRAY, bg), 18) + 2;
            }
        }
    }
    void drawPie(Screen& s, const Chart& c, const std::vector<int>& rows, uint8_t bg) {
        std::vector<double> v;
        std::vector<std::u32string> lab;
        double total = 0;
        for (int r : rows) {
            double x;
            if (!parseNum(c.rows[r].v[0], x) || x <= 0) continue;
            v.push_back(x);
            lab.push_back(c.rows[r].label);
            total += x;
        }
        if (total <= 0) {
            centred(s, H / 2, U("A pie chart needs positive values"), AT(LIGHTGRAY, bg));
            return;
        }
        Pix px;
        px.init(W, H * 2);
        int cx = W / 2, cy = H;  // pixel centre (cells are 2 pixels tall)
        double r = std::min((double)(H - 9), W / 4.0 * 0.9);
        // half-block pixels are 9 wide and 8 tall (a 9 x 16 cell holds two), so a circle is
        // a little narrower in pixels than it is tall
        double ry = r, rx = ry * 8.0 / 9.0;
        std::vector<double> ends;
        double acc = 0;
        for (double x : v) {
            acc += x / total;
            ends.push_back(acc);
        }
        for (int y = (int)(cy - ry); y <= (int)(cy + ry); ++y)
            for (int x = (int)(cx - rx); x <= (int)(cx + rx); ++x) {
                double dx = (x - cx) / rx, dy = (y - cy) / ry;
                if (dx * dx + dy * dy > 1.0) continue;
                double ang = std::atan2(dx, -dy);  // from 12 o'clock, clockwise
                if (ang < 0) ang += 2 * kPi;
                double f = ang / (2 * kPi);
                size_t k = 0;
                while (k + 1 < ends.size() && f > ends[k]) ++k;
                px.set(x, y, kColor[k % 8]);
            }
        px.blit(s, 0, 0, bg);
        centred(s, 1, c.title, AT(WHITE, bg));
        centred(s, 2, c.subtitle, AT(YELLOW, bg));
        // labels around the pie
        double start = 0;
        for (size_t k = 0; k < v.size(); ++k) {
            double mid = (start + ends[k]) / 2 * 2 * kPi;
            start = ends[k];
            double lx = cx + std::sin(mid) * (rx + 3), ly = cy - std::cos(mid) * (ry + 3);
            int tx = (int)std::lround(lx), ty = (int)std::lround(ly / 2);
            char pct[16];
            std::snprintf(pct, sizeof pct, " %.0f%%", v[k] / total * 100);
            std::u32string t = lab[k] + U(pct);
            if (std::sin(mid) < 0) tx -= (int)t.size();
            tx = std::clamp(tx, 0, std::max(0, W - (int)t.size()));
            ty = std::clamp(ty, 3, H - 4);
            s.text(tx, ty, t, AT(kColor[k % 8], bg));
        }
    }

    // ---------------------------------------------------------------- slide show
    void next(int d) {
        int n = (int)charts.size();
        cur += d;
        if (cur >= n) {
            cur = n - 1;
            screen = S_SHOWMENU;
            say(U("End of the slide show"));
        }
        if (cur < 0) cur = 0;
        showTimer = 0;
        showStart = 0;
    }
    void showKey(const Key& k) {
        switch (k.vk) {
            case VK_ESCAPE: screen = S_SHOWMENU; return;
            case VK_PRIOR:
            case VK_LEFT:
            case VK_UP:
            case VK_BACK: next(-1); return;
            case VK_HOME: cur = 0; return;
            default: next(1); return;
        }
    }

    // ---------------------------------------------------------------- files
    static std::string esc(const std::u32string& s) {
        std::string o = toUtf8(s);
        std::string r;
        for (char c : o) {
            if (c == '\\') r += "\\\\";
            else if (c == '|') r += "\\p";
            else if (c == '\n') r += "\\n";
            else r += c;
        }
        return r;
    }
    static std::u32string unesc(const std::string& s) {
        std::string r;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                char n = s[++i];
                r += n == 'p' ? '|' : n == 'n' ? '\n' : n;
            } else r += s[i];
        }
        return fromUtf8(r);
    }
    static std::vector<std::string> splitBar(const std::string& s) {
        std::vector<std::string> v;
        std::string cur;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                cur += s[i];
                cur += s[++i];
            } else if (s[i] == '|') {
                v.push_back(cur);
                cur.clear();
            } else cur += s[i];
        }
        v.push_back(cur);
        return v;
    }
    std::string serialize() const {
        std::string o = "; Harvard Graphics presentation (RetroWrite)\r\n";
        for (const Chart& c : charts) {
            o += "\r\n[Chart]\r\nType=" + std::string(kTypeName[c.type]) + "\r\n";
            o += "Title=" + esc(c.title) + "\r\nSubtitle=" + esc(c.subtitle) + "\r\nFootnote=" + esc(c.footnote) + "\r\n";
            if (c.type == CT_BAR || c.type == CT_LINE) o += "XTitle=" + esc(c.xtitle) + "\r\nYTitle=" + esc(c.ytitle) + "\r\n";
            if (c.stacked) o += "Stacked=1\r\n";
            if (c.type == CT_TITLE || c.type == CT_BULLET)
                for (const auto& l : c.lines)
                    if (!l.empty()) o += "Line=" + esc(l) + "\r\n";
            if (c.type >= CT_BAR) {
                o += "Series=";
                for (int k = 0; k < kSeries; ++k) o += (k ? "|" : "") + esc(c.series[k]);
                o += "\r\n";
                for (const Row& r : c.rows) {
                    bool any = !r.label.empty();
                    for (int k = 0; k < kSeries; ++k) any = any || !r.v[k].empty();
                    if (!any) continue;
                    o += "Row=" + esc(r.label);
                    for (int k = 0; k < kSeries; ++k) o += "|" + esc(r.v[k]);
                    o += "\r\n";
                }
            }
        }
        return o;
    }
    bool parse(const std::string& text) {
        std::vector<Chart> out;
        Chart* c = nullptr;
        int li = 0, ri = 0;
        size_t a = 0;
        while (a < text.size()) {
            size_t b = text.find('\n', a);
            std::string line = text.substr(a, b == std::string::npos ? std::string::npos : b - a);
            a = b == std::string::npos ? text.size() : b + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == ';') continue;
            if (line == "[Chart]") {
                out.push_back(Chart{});
                c = &out.back();
                li = ri = 0;
                continue;
            }
            if (!c) continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "Type") {
                for (int t = 0; t < CT_COUNT; ++t)
                    if (v == kTypeName[t]) c->type = t;
            } else if (k == "Title") c->title = unesc(v);
            else if (k == "Subtitle") c->subtitle = unesc(v);
            else if (k == "Footnote") c->footnote = unesc(v);
            else if (k == "XTitle") c->xtitle = unesc(v);
            else if (k == "YTitle") c->ytitle = unesc(v);
            else if (k == "Stacked") c->stacked = v == "1";
            else if (k == "Line" && li < kBullets) c->lines[li++] = unesc(v);
            else if (k == "Series") {
                auto p = splitBar(v);
                for (int s = 0; s < kSeries && s < (int)p.size(); ++s) c->series[s] = unesc(p[s]);
            } else if (k == "Row" && ri < kRows) {
                auto p = splitBar(v);
                c->rows[ri].label = unesc(p[0]);
                for (int s = 0; s < kSeries && s + 1 < (int)p.size(); ++s) c->rows[ri].v[s] = unesc(p[s + 1]);
                ++ri;
            }
        }
        if (out.empty()) return false;
        charts = out;
        cur = 0;
        return true;
    }
    static bool readFile(const std::wstring& p, std::string& out) {
        FILE* f = _wfopen(p.c_str(), L"rb");
        if (!f) return false;
        char buf[8192];
        size_t n;
        out.clear();
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        std::fclose(f);
        if (out.size() >= 3 && (unsigned char)out[0] == 0xEF && (unsigned char)out[1] == 0xBB) out.erase(0, 3);
        return true;
    }
    static bool writeFile(const std::wstring& p, const std::string& d) {
        FILE* f = _wfopen(p.c_str(), L"wb");
        if (!f) return false;
        bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size();
        return std::fclose(f) == 0 && ok;
    }
    void getPres() {
        auto doGet = [this]() {
            askFile(U("Get presentation (.HGP): "), [this](const std::wstring& p0) {
                std::wstring p = p0;
                if (extOf(p).empty()) p += L".hgp";
                std::string t;
                if (!readFile(p, t)) {
                    error("File not found");
                    return;
                }
                if (!parse(t)) {
                    error("That is not a Harvard Graphics presentation");
                    return;
                }
                path = p;
                dirty = false;
                A.addRecent(p);
                say(U("Got ") + fromW(fileNameOf(p)) + U(": ") + itou((long long)charts.size()) + U(" chart(s)"));
                go(S_MAIN);
            });
        };
        if (dirty)
            askYN(U("The presentation has changed. Throw away the changes (Y/N)? "), [doGet](bool y) {
                if (y) doGet();
            });
        else doGet();
    }
    void savePres(std::function<void()> then) {
        if (path.empty()) {
            savePresAs(then);
            return;
        }
        if (!writeFile(path, serialize())) {
            error("The presentation could not be saved");
            return;
        }
        dirty = false;
        say(U("Saved ") + fromW(fileNameOf(path)));
        if (then) then();
    }
    void savePresAs(std::function<void()> then) {
        askFile(U("Save presentation as: "), [this, then](const std::wstring& p0) {
            std::wstring p = p0;
            if (extOf(p).empty()) p += L".hgp";
            path = p;
            A.addRecent(p);
            savePres(then);
        }, path.empty() ? U"" : fromW(path));
    }
    void newPres() {
        auto doNew = [this]() {
            charts.clear();
            charts.push_back(Chart{});
            charts[0].type = CT_TITLE;
            cur = 0;
            path.clear();
            dirty = false;
            say(U("New presentation"));
            go(S_MAIN);
        };
        if (dirty)
            askYN(U("Throw away the changes to this presentation (Y/N)? "), [doNew](bool y) {
                if (y) doNew();
            });
        else doNew();
    }
    void importCsv() {
        askFile(U("Import data from (.CSV): "), [this](const std::wstring& p) {
            std::string t;
            if (!readFile(p, t)) {
                error("File not found");
                return;
            }
            Chart& c = charts[cur];
            if (c.type < CT_BAR) c.type = CT_BAR;
            std::vector<std::vector<std::u32string>> table;
            size_t a = 0;
            while (a < t.size()) {
                size_t b = t.find('\n', a);
                std::string line = t.substr(a, b == std::string::npos ? std::string::npos : b - a);
                a = b == std::string::npos ? t.size() : b + 1;
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;
                char sep = line.find('\t') != std::string::npos ? '\t' : line.find(';') != std::string::npos && line.find(',') == std::string::npos ? ';' : ',';
                std::vector<std::u32string> cells;
                std::string cell;
                bool q = false;
                for (size_t i = 0; i < line.size(); ++i) {
                    char ch = line[i];
                    if (ch == '"') {
                        if (q && i + 1 < line.size() && line[i + 1] == '"') {
                            cell += '"';
                            ++i;
                        } else q = !q;
                    } else if (ch == sep && !q) {
                        cells.push_back(fromUtf8(cell));
                        cell.clear();
                    } else cell += ch;
                }
                cells.push_back(fromUtf8(cell));
                table.push_back(cells);
            }
            if (table.empty()) {
                error("The file is empty");
                return;
            }
            size_t first = 0;
            double dummy;
            if (table[0].size() > 1 && !parseNum(table[0][1], dummy)) {  // a header row: series names
                for (int k = 0; k < kSeries && k + 1 < (int)table[0].size(); ++k) c.series[k] = table[0][k + 1];
                first = 1;
            }
            for (Row& r : c.rows) r = Row{};
            int n = 0;
            for (size_t i = first; i < table.size() && n < kRows; ++i, ++n) {
                c.rows[n].label = table[i][0];
                for (int k = 0; k < kSeries && k + 1 < (int)table[i].size(); ++k) c.rows[n].v[k] = table[i][k + 1];
            }
            dirty = true;
            say(U("Imported ") + itou(n) + U(" row(s) into chart ") + itou(cur + 1) + U(" - F2 draws it"));
        });
    }
    std::u32string presText() const {
        std::u32string o;
        int i = 0;
        for (const Chart& c : charts) {
            ++i;
            o += U("Chart ") + itou(i) + U(" (") + U(kTypeName[c.type]) + U(")\n");
            if (c.type == CT_TITLE) {
                for (const auto& l : c.lines)
                    if (!l.empty()) o += l + U("\n");
            } else {
                if (!c.title.empty()) o += c.title + U("\n");
                if (!c.subtitle.empty()) o += c.subtitle + U("\n");
                if (c.type == CT_BULLET) {
                    for (const auto& l : c.lines)
                        if (!l.empty()) o += U("  * ") + l + U("\n");
                } else {
                    int ns = 1;
                    for (int k = 1; k < kSeries; ++k)
                        for (const Row& r : c.rows)
                            if (!r.v[k].empty()) ns = std::max(ns, k + 1);
                    if (c.type == CT_PIE) ns = 1;
                    std::u32string head = U("\t");
                    for (int k = 0; k < ns; ++k) head += c.series[k] + (k + 1 < ns ? U("\t") : U(""));
                    o += head + U("\n");
                    for (const Row& r : c.rows) {
                        bool any = !r.label.empty();
                        for (int k = 0; k < ns; ++k) any = any || !r.v[k].empty();
                        if (!any) continue;
                        std::u32string line = r.label;
                        for (int k = 0; k < ns; ++k) line += U("\t") + r.v[k];
                        o += line + U("\n");
                    }
                }
            }
            if (!c.footnote.empty()) o += c.footnote + U("\n");
            o += U("\n");
        }
        return o;
    }
    void exportText(bool print) {
        int keep = A.curEd;
        Editor* e = A.newDoc();
        e->insertText(presText());
        e->docHome(false);
        e->doc->dirty = !print;
        if (print) {
            std::wstring err;
            if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
            A.closeDoc(A.curEd);
            A.selectDoc(std::min(keep, (int)A.eds.size() - 1));
            return;
        }
        say(U("The presentation's text is in a new document: Ctrl-Shift-L, then a word processor, shows it."));
    }

    // ---------------------------------------------------------------- help
    void drawHelp(Screen& s) {
        s.clear(cText);
        s.text(2, 1, "Harvard Graphics  Help", cHi);
        static const char* lines[] = {
            "Main Menu: type the number of a choice, or move the bar and press Enter.",
            "",
            "Making a chart: 1 Create new chart, pick the type, then fill in the",
            "data screen: Tab/Enter moves to the next field, the arrows move around",
            "the table, F7 deletes a table row or bullet, F9 changes the chart type",
            "(Bar - Line - Pie keep the same data).",
            "",
            "F2 draws the chart on the screen.  F10 or Esc returns to the Main Menu.",
            "",
            "4 Get/Save/Remove keeps presentations in .HGP files (plain text),",
            "removes and reorders charts.  5 Import/Export reads chart data from a",
            ".CSV file (first column labels, up to four series; a header row names",
            "the series) and copies all the charts' text into a new document.",
            "",
            "7 Slide show: shows the charts full screen.  Space or Enter for the",
            "next chart, PgUp the previous one, Esc stops.  The advance can also be",
            "timed (3, 5 or 10 seconds).",
            "",
            "Press any key to continue.",
        };
        for (int i = 0; i < (int)(sizeof(lines) / sizeof(lines[0])) && 3 + i < H - 1; ++i) s.text(4, 3 + i, lines[i], cText, W - 6);
    }

};

}  // namespace

Theme* makeHarvardTheme(App& a) { return new HarvardTheme(a); }
