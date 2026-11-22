// magellan.cpp - Lotus Magellan (Lotus Development, 1988): "explore your hard disk". The file list
// on the left and the viewer on the right, which shows the highlighted file's contents (text,
// word processor documents, anything else as a hex dump) as you move down the list. F2 Explore
// looks for words in every file under the current directory and lists the files ranked by how
// well they match, with the words lit up in the viewer; F3 Gather collects the marked files (or
// the lines Explore found) into a new document; F4 Launch opens a file with its program (text
// files in the Norton Editor look); "/" or F10 is the Lotus-style command menu on the top lines.
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <thread>
#include "look.h"
#include "fileio.h"

using namespace look;

namespace {

std::wstring joinP(const std::wstring& d, const std::wstring& n) {
    if (d.empty()) return n;
    if (d.back() == L'\\') return d + n;
    return d + L"\\" + n;
}
std::wstring parentP(const std::wstring& d) {
    if (d.size() <= 3) return d;
    std::wstring t = d;
    if (t.back() == L'\\') t.pop_back();
    size_t s = t.find_last_of(L'\\');
    if (s == std::wstring::npos) return d;
    if (s == 2) return t.substr(0, 3);
    return t.substr(0, s);
}
std::u32string lowerU(std::u32string s) {
    for (auto& c : s)
        if (c < 0x10000) c = (char32_t)towlower((wint_t)c);
    return s;
}
std::u32string commas(unsigned long long n) {
    std::string s = std::to_string(n), o;
    int k = 0;
    for (int i = (int)s.size() - 1; i >= 0; --i) {
        o.insert(o.begin(), s[i]);
        if (++k % 3 == 0 && i > 0) o.insert(o.begin(), ',');
    }
    return U(o.c_str());
}

// the viewer's text of a file
std::vector<std::u32string> viewLines(const std::wstring& path, std::u32string& kind) {
    std::vector<std::u32string> out;
    std::wstring x = extOf(path);
    if (x == L".rtf" || x == L".docx" || x == L".doc" || x == L".dot") {
        Document d;
        std::wstring err;
        if (loadDocument(path, d, err)) {
            for (const Para& p : d.paras) {
                std::u32string l;
                for (const Ch& c : p.t) l += c.c == U'\t' ? U' ' : (char32_t)c.c;
                out.push_back(l);
            }
            kind = x == L".rtf" ? U"Rich Text" : U"Word document";
            return out;
        }
    }
    std::string raw;
    if (!readFileBytes(path, raw)) {
        kind = U"can't read";
        return out;
    }
    if (raw.size() > (8u << 20)) raw.resize(8u << 20);
    size_t nul = raw.find('\0');
    if (nul != std::string::npos && nul < 4096) {
        kind = U"binary (hex)";
        size_t n = std::min<size_t>(raw.size(), 64 * 1024);
        for (size_t o = 0; o < n; o += 16) {
            char b[96];
            int k = std::snprintf(b, sizeof b, "%06X ", (unsigned)o);
            std::u32string l = U(b);
            (void)k;
            std::u32string asc;
            for (size_t i = 0; i < 16; ++i) {
                if (o + i < n) {
                    unsigned char c = (unsigned char)raw[o + i];
                    std::snprintf(b, sizeof b, " %02X", c);
                    l += U(b);
                    asc += (c >= 32 && c < 127) ? (char32_t)c : U'.';
                } else {
                    l += U"   ";
                }
            }
            out.push_back(l + U"  " + asc);
        }
        return out;
    }
    bool valid = false;
    std::u32string t = fromUtf8(raw, &valid);
    if (!valid) t = fromCodepage(raw, 437);
    kind = U"text";
    std::u32string l;
    for (char32_t c : t) {
        if (c == U'\n') {
            out.push_back(l);
            l.clear();
        } else if (c == U'\r') {
        } else if (c == U'\t') {
            do l += U' '; while (l.size() % 8);
        } else {
            l += c;
        }
    }
    if (!l.empty()) out.push_back(l);
    return out;
}

struct FileItem {
    std::wstring name, dir;  // dir: Explore results live anywhere under the start
    bool isDir = false, marked = false;
    unsigned long long size = 0, mtime = 0;
    int score = 0;
    std::wstring full() const { return joinP(dir, name); }
};

// Explore: a background scan of the files under a directory
struct Explorer {
    std::thread th;
    std::atomic<bool> cancel{false}, done{true};
    std::mutex mu;
    std::vector<FileItem> hits;
    int files = 0;
    std::wstring current;
    void stop() {
        cancel = true;
        if (th.joinable()) th.join();
    }
    void start(const std::wstring& root, std::vector<std::u32string> words, void* hwnd) {
        stop();
        cancel = false;
        done = false;
        {
            std::lock_guard<std::mutex> g(mu);
            hits.clear();
            files = 0;
        }
        th = std::thread([this, root, words, hwnd] {
            std::vector<std::wstring> stack{root};
            DWORD last = GetTickCount();
            while (!stack.empty() && !cancel) {
                std::wstring d = stack.back();
                stack.pop_back();
                {
                    std::lock_guard<std::mutex> g(mu);
                    current = d;
                }
                for (const DirEntry& e : listDir(d, L"*")) {
                    if (cancel) break;
                    if (e.name == L"." || e.name == L"..") continue;
                    if (e.dir) {
                        stack.push_back(joinP(d, e.name));
                        continue;
                    }
                    if (e.size > (4u << 20)) continue;
                    std::wstring p = joinP(d, e.name);
                    std::u32string kind;
                    std::vector<std::u32string> lines = viewLines(p, kind);
                    if (kind == U"binary (hex)") continue;
                    int score = 0, found = 0;
                    std::u32string nameL = lowerU(fromW(e.name));
                    for (const auto& w : words) {
                        int n = 0;
                        if (nameL.find(w) != std::u32string::npos) n += 5;
                        for (const auto& l : lines) {
                            std::u32string ll = lowerU(l);
                            for (size_t a = ll.find(w); a != std::u32string::npos; a = ll.find(w, a + w.size())) ++n;
                        }
                        if (n) ++found;
                        score += n;
                    }
                    if (found == (int)words.size() && words.size() > 1) score *= 2;  // all the words: closer
                    std::lock_guard<std::mutex> g(mu);
                    ++files;
                    if (score > 0) {
                        FileItem f;
                        f.name = e.name;
                        f.dir = d;
                        f.size = e.size;
                        f.mtime = e.mtime;
                        f.score = score;
                        hits.push_back(f);
                    }
                    if (GetTickCount() - last > 150) {
                        last = GetTickCount();
                        if (hwnd) InvalidateRect((HWND)hwnd, nullptr, FALSE);
                    }
                }
            }
            done = true;
            if (hwnd) InvalidateRect((HWND)hwnd, nullptr, FALSE);
        });
    }
    ~Explorer() { stop(); }
};

struct MenuCmd {
    const char* name;
    const char* help;
};
const MenuCmd kMenu[] = {
    {"Copy", "Copy the marked files (or the highlighted file) to another directory"},
    {"Move", "Move the marked files (or the highlighted file) to another directory"},
    {"Erase", "Delete the marked files (or the highlighted file)"},
    {"Rename", "Give the highlighted file a new name"},
    {"Mkdir", "Make a new directory here"},
    {"Filter", "Show only the files that match a pattern (*.TXT;*.DOC)"},
    {"Sort", "Sort the list by name, extension, size or date"},
    {"Directory", "Go to another drive or directory"},
    {"Quit", "Leave Magellan"},
};
const int kMenuN = (int)(sizeof(kMenu) / sizeof(kMenu[0]));

class MagellanTheme : public LookBase {
public:
    explicit MagellanTheme(App& a) : LookBase(a) {
        dir = A.cwd();
        mask = L"*";
        reread();
        msg = U("Welcome to Magellan.  F2 Explore  F3 Gather  F4 Launch  / Menu  F1 Help");
    }
    ~MagellanTheme() override { ex.stop(); }
    const wchar_t* name() const override { return L"Lotus Magellan"; }

    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.curOn = false;
        pollExplore();
        s.clear(cText);
        // title, or the command menu
        if (menuOn) drawMenu(s);
        else drawTitle(s);
        int top = 2, bot = H - 3;  // panels from row 2 to bot-1
        int lw = zoom ? 0 : std::min(36, std::max(28, W * 2 / 5));
        listW = lw;
        if (!zoom) drawList(s, 0, top, lw, bot - top);
        drawViewer(s, lw, top, W - lw, bot - top);
        drawInfo(s, bot);
        drawKeys(s);
        if (help) drawHelp(s);
        if (pr.type != Prompt::NONE) {
            s.fill(0, H - 3, W, 1, U' ', cPrompt);
            drawPrompt(s, 1, H - 3, cPrompt, cInput, W - 2);
        }
    }

    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (help) {
            help = false;
            eatChar = true;
            return;
        }
        if (promptKey(k)) return;
        if (menuOn) {
            menuKey(k);
            return;
        }
        msg.clear();
        if (k.vk >= FK(1) && k.vk <= FK(10)) {
            eatChar = true;
            fkey(k.vk - FK(1) + 1, k);
            return;
        }
        if (k.ctrl && k.vk == 'N') { eatChar = true; nextHit(1); return; }
        if (k.ctrl && k.vk == 'P') { eatChar = true; nextHit(-1); return; }
        if (k.ctrl || k.alt) return;
        switch (k.vk) {
            case VK_TAB:
                eatChar = true;
                if (!zoom) viewFocus = !viewFocus;
                return;
            case VK_ESCAPE:
                eatChar = true;
                if (zoom) zoom = false;
                else if (exploring) leaveExplore();
                else if (viewFocus) viewFocus = false;
                return;
            case VK_RETURN:
                eatChar = true;
                enter();
                return;
            case VK_BACK:
                eatChar = true;
                if (!exploring) chdir(parentP(dir));
                return;
            case VK_INSERT: toggleMark(); return;
            default: break;
        }
        if (viewFocus || zoom) viewKey(k);
        else listKey(k);
    }

    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (menuOn) {
            char32_t u = upc(c);
            for (int i = 0; i < kMenuN; ++i)
                if ((char32_t)kMenu[i].name[0] == u) {
                    menuSel = i;
                    menuRun();
                    return;
                }
            return;
        }
        if (c == U'/') {
            openMenu();
            return;
        }
        if (c == U' ' && !viewFocus) {
            toggleMark();
            return;
        }
        // a letter: the next file starting with it
        if (!viewFocus && c > U' ' && !items.empty()) {
            char32_t u = upc(c);
            int n = (int)items.size();
            for (int j = 1; j <= n; ++j) {
                int i = (sel + j) % n;
                if (!items[i].name.empty() && upc((char32_t)items[i].name[0]) == u) {
                    sel = i;
                    loadView();
                    return;
                }
            }
        }
    }

    void onMouse(int x, int y, MouseEv ev) override {
        if (pr.type != Prompt::NONE) return;
        if (help) {
            if (ev == ME_DOWN) help = false;
            return;
        }
        if (menuOn) {
            if (ev == ME_DOWN) {
                for (int i = 0; i < kMenuN; ++i)
                    if (y == 0 && x >= menuX[i] && x < menuX[i] + (int)std::strlen(kMenu[i].name)) {
                        menuSel = i;
                        menuRun();
                        return;
                    }
                menuOn = false;
            }
            return;
        }
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (y == H - 1 || y == H - 2) {  // the key legend
            int slot = std::clamp(x * 10 / std::max(1, W), 0, 9);
            Key k{};
            k.vk = FK(slot + 1);
            onKey(k);
            return;
        }
        if (x < listW && y >= listY0 && y < listY0 + listRows) {
            int i = listTop + (y - listY0);
            if (i < (int)items.size()) {
                viewFocus = false;
                if (i != sel) {
                    sel = i;
                    loadView();
                }
                if (ev == ME_DBL) enter();
            }
        } else if (x >= listW) {
            viewFocus = true;
            if (ev == ME_DBL) zoom = !zoom;
        }
    }

    void onWheel(int lines) override {
        if (viewFocus || zoom || x0Wheel()) {
            vTop = std::clamp(vTop + lines, 0, std::max(0, (int)vLines.size() - 1));
        } else {
            moveSel(lines);
        }
    }

    bool idle() const override { return pr.type == Prompt::NONE && !menuOn && !help; }
    bool requestClose() override {
        pr = Prompt{};
        A.quit();
        return false;
    }

private:
    // colours (Magellan's blue screens)
    uint8_t cText = AT(LIGHTGRAY, BLUE), cTitle = AT(BLACK, CYAN), cTitleHi = AT(WHITE, CYAN);
    uint8_t cFrame = AT(LIGHTCYAN, BLUE), cFrameAct = AT(WHITE, BLUE), cHead = AT(YELLOW, BLUE);
    uint8_t cSel = AT(BLACK, CYAN), cSelDim = AT(BLUE, LIGHTGRAY), cMark = AT(YELLOW, BLUE), cMarkSel = AT(YELLOW, CYAN);
    uint8_t cDir = AT(WHITE, BLUE), cHit = AT(BLACK, YELLOW), cKeyNum = AT(WHITE, BLACK), cKeyText = AT(BLACK, CYAN);
    uint8_t cPrompt = AT(WHITE, BLUE), cInput = AT(BLACK, LIGHTGRAY), cInfo = AT(LIGHTCYAN, BLUE), cBar = AT(LIGHTGREEN, BLUE);

    std::wstring dir, mask;
    std::vector<FileItem> items, saved;
    int sel = 0, listTop = 0, savedSel = 0;
    int listW = 32, listY0 = 3, listRows = 10, viewRows = 10;
    bool viewFocus = false, zoom = false, help = false, menuOn = false, exploring = false;
    int menuSel = 0, menuX[kMenuN] = {};
    int sortBy = 0;  // 0 name, 1 extension, 2 size, 3 date
    // viewer
    std::vector<std::u32string> vLines;
    std::u32string vKind;
    std::wstring vPath;
    int vTop = 0, vLeft = 0;
    // explore
    Explorer ex;
    std::vector<std::u32string> words;
    std::u32string wordsText;
    bool exDoneSeen = true;

    bool x0Wheel() const { return false; }

    // ---------------------------------------------------------------- the list
    void sortItems(std::vector<FileItem>& v) {
        std::stable_sort(v.begin(), v.end(), [this](const FileItem& a, const FileItem& b) {
            if (a.name == L"..") return b.name != L"..";
            if (b.name == L"..") return false;
            if (a.isDir != b.isDir) return a.isDir;
            switch (sortBy) {
                case 1: {
                    std::wstring xa = extOf(a.name), xb = extOf(b.name);
                    if (xa != xb) return xa < xb;
                    break;
                }
                case 2:
                    if (a.size != b.size) return a.size > b.size;
                    break;
                case 3:
                    if (a.mtime != b.mtime) return a.mtime > b.mtime;
                    break;
                default: break;
            }
            return lowerW(a.name) < lowerW(b.name);
        });
    }
    void reread(const std::wstring& keepName = L"") {
        std::wstring keep = keepName;
        if (keep.empty() && sel >= 0 && sel < (int)items.size()) keep = items[sel].name;
        items.clear();
        if (dir.size() > 3) {
            FileItem up;
            up.name = L"..";
            up.dir = dir;
            up.isDir = true;
            items.push_back(up);
        }
        std::vector<DirEntry> all = listDir(dir, L"*");
        for (const DirEntry& e : all) {
            if (e.name == L"." || e.name == L"..") continue;
            if (!e.dir && mask != L"*" && mask != L"*.*") {
                bool ok = false;
                size_t a = 0;
                while (a <= mask.size()) {
                    size_t b = mask.find(L';', a);
                    std::wstring m = mask.substr(a, b == std::wstring::npos ? std::wstring::npos : b - a);
                    if (!m.empty() && PathMatchSpecLite(e.name, m)) ok = true;
                    if (b == std::wstring::npos) break;
                    a = b + 1;
                }
                if (!ok) continue;
            }
            FileItem f;
            f.name = e.name;
            f.dir = dir;
            f.isDir = e.dir;
            f.size = e.size;
            f.mtime = e.mtime;
            items.push_back(f);
        }
        sortItems(items);
        sel = items.size() > 1 && items[0].name == L".." ? 1 : 0;
        for (int i = 0; i < (int)items.size(); ++i)
            if (items[i].name == keep) sel = i;
        loadView();
    }
    static bool PathMatchSpecLite(const std::wstring& name, const std::wstring& pat) {
        std::wstring p = lowerW(pat), t = lowerW(name);
        size_t pi = 0, ti = 0, star = std::wstring::npos, mark = 0;
        while (ti < t.size()) {
            if (pi < p.size() && (p[pi] == L'?' || p[pi] == t[ti])) {
                ++pi;
                ++ti;
            } else if (pi < p.size() && p[pi] == L'*') {
                star = pi++;
                mark = ti;
            } else if (star != std::wstring::npos) {
                pi = star + 1;
                ti = ++mark;
            } else {
                return false;
            }
        }
        while (pi < p.size() && p[pi] == L'*') ++pi;
        if (pi == p.size()) return true;
        // "*.*" matches names without a dot too
        return p.substr(pi) == L".*";
    }
    void chdir(const std::wstring& d) {
        if (!isDir(d)) {
            error(L"Not a directory: " + d);
            return;
        }
        std::wstring from = dir;
        dir = d;
        if (dir.size() == 2 && dir[1] == L':') dir += L'\\';
        // coming up: keep the directory we were in highlighted
        std::wstring keep;
        if (from.size() > dir.size() && from.compare(0, dir.size(), dir) == 0) keep = fileNameOf(from);
        sel = -1;
        reread(keep);
    }
    void moveSel(int d) {
        if (items.empty()) return;
        int n = std::clamp(sel + d, 0, (int)items.size() - 1);
        if (n != sel) {
            sel = n;
            loadView();
        }
    }
    void listKey(const Key& k) {
        switch (k.vk) {
            case VK_UP: moveSel(-1); break;
            case VK_DOWN: moveSel(1); break;
            case VK_PRIOR: moveSel(-(listRows - 1)); break;
            case VK_NEXT: moveSel(listRows - 1); break;
            case VK_HOME: moveSel(-1000000); break;
            case VK_END: moveSel(1000000); break;
            case VK_RIGHT: viewFocus = true; break;
            default: break;
        }
    }
    void toggleMark() {
        if (sel < 0 || sel >= (int)items.size() || items[sel].isDir) return;
        items[sel].marked = !items[sel].marked;
        moveSel(1);
    }
    void enter() {
        if (sel < 0 || sel >= (int)items.size()) return;
        const FileItem& f = items[sel];
        if (f.isDir) {
            if (exploring) leaveExplore();
            chdir(f.name == L".." ? parentP(dir) : f.full());
            return;
        }
        zoom = !zoom;
    }

    // ---------------------------------------------------------------- the viewer
    void loadView() {
        vLines.clear();
        vKind.clear();
        vTop = vLeft = 0;
        vPath.clear();
        if (sel < 0 || sel >= (int)items.size()) return;
        const FileItem& f = items[sel];
        if (f.isDir) {
            vKind = U"directory";
            std::wstring p = f.name == L".." ? parentP(dir) : f.full();
            vPath = p;
            int nd = 0, nf = 0;
            unsigned long long bytes = 0;
            for (const DirEntry& e : listDir(p, L"*")) {
                if (e.name == L"." || e.name == L"..") continue;
                if (e.dir) ++nd;
                else {
                    ++nf;
                    bytes += e.size;
                }
                if (nd + nf <= 400) vLines.push_back((e.dir ? U"  \x25BA " : U"    ") + fromW(e.name));
            }
            vLines.insert(vLines.begin(), U"");
            vLines.insert(vLines.begin(), U" " + itou(nf) + U" files, " + itou(nd) + U" directories, " + commas(bytes) + U" bytes");
            return;
        }
        vPath = f.full();
        vLines = viewLines(vPath, vKind);
        if (!words.empty()) {
            int h = firstHitFrom(0, 1);
            if (h >= 0) vTop = std::max(0, h - 2);
        }
    }
    bool lineHits(const std::u32string& l) const {
        std::u32string ll = lowerU(l);
        for (const auto& w : words)
            if (ll.find(w) != std::u32string::npos) return true;
        return false;
    }
    int firstHitFrom(int from, int dir) const {
        for (int i = from; i >= 0 && i < (int)vLines.size(); i += dir)
            if (lineHits(vLines[i])) return i;
        return -1;
    }
    void nextHit(int dir) {
        if (words.empty()) {
            say(U("Explore (F2) first: Ctrl+N and Ctrl+P go to the next and previous place a word was found."));
            return;
        }
        int h = firstHitFrom(vTop + 2 + dir, dir);
        if (h < 0) {
            say(U("No more matches in this file."));
            return;
        }
        vTop = std::max(0, h - 2);
    }
    void viewKey(const Key& k) {
        int maxTop = std::max(0, (int)vLines.size() - 1);
        switch (k.vk) {
            case VK_UP: vTop = std::max(0, vTop - 1); break;
            case VK_DOWN: vTop = std::min(maxTop, vTop + 1); break;
            case VK_PRIOR: vTop = std::max(0, vTop - (viewRows - 1)); break;
            case VK_NEXT: vTop = std::min(maxTop, vTop + (viewRows - 1)); break;
            case VK_HOME: vTop = 0; vLeft = 0; break;
            case VK_END: vTop = std::max(0, (int)vLines.size() - viewRows); break;
            case VK_LEFT:
                if (vLeft == 0 && !zoom) viewFocus = false;
                vLeft = std::max(0, vLeft - 8);
                break;
            case VK_RIGHT: vLeft += 8; break;
            default: break;
        }
    }

    // ---------------------------------------------------------------- explore
    void explore() {
        ask(U("Explore for: "), wordsText, [this](const std::u32string& t) {
            std::vector<std::u32string> w;
            std::u32string cur;
            for (char32_t c : t + U" ") {
                if (c == U' ' || c == U',') {
                    if (cur.size() >= 2) w.push_back(lowerU(cur));
                    cur.clear();
                } else {
                    cur += c;
                }
            }
            if (w.empty()) {
                say(U("Type one or more words (two letters or more) to explore for."));
                return;
            }
            wordsText = t;
            words = w;
            if (!exploring) {
                saved = items;
                savedSel = sel;
            }
            exploring = true;
            items.clear();
            sel = 0;
            exDoneSeen = false;
            ex.start(dir, w, A.hwnd);
            loadView();
        });
    }
    void pollExplore() {
        if (!exploring) return;
        std::vector<FileItem> h;
        {
            std::lock_guard<std::mutex> g(ex.mu);
            h = ex.hits;
        }
        std::stable_sort(h.begin(), h.end(), [](const FileItem& a, const FileItem& b) { return a.score > b.score; });
        std::wstring keep = sel >= 0 && sel < (int)items.size() ? items[sel].full() : L"";
        // keep the marks made while the scan runs
        for (FileItem& f : h)
            for (const FileItem& o : items)
                if (o.marked && o.full() == f.full()) f.marked = true;
        bool changed = h.size() != items.size();
        items = h;
        sel = 0;
        for (int i = 0; i < (int)items.size(); ++i)
            if (items[i].full() == keep) sel = i;
        if ((changed && keep.empty()) || (sel < (int)items.size() && !items.empty() && items[sel].full() != vPath))
            loadView();
        if (ex.done && !exDoneSeen) {
            exDoneSeen = true;
            msg = items.empty() ? U("Nothing found.  Esc returns to the directory.")
                                : itou((long long)items.size()) + U(" files match, best first.  Ctrl+N next match  F3 Gather  Esc returns");
        }
    }
    void leaveExplore() {
        ex.stop();
        exploring = false;
        words.clear();
        items = saved;
        sel = std::min(savedSel, (int)items.size() - 1);
        loadView();
    }

    // ---------------------------------------------------------------- gather, launch
    std::vector<int> chosen() {
        std::vector<int> v;
        for (int i = 0; i < (int)items.size(); ++i)
            if (items[i].marked) v.push_back(i);
        if (v.empty() && sel >= 0 && sel < (int)items.size() && !items[sel].isDir) v.push_back(sel);
        return v;
    }
    void gather() {
        std::vector<int> v = chosen();
        if (v.empty()) {
            say(U("Highlight or mark (Space) the files to gather."));
            return;
        }
        std::u32string out;
        int n = 0;
        for (int i : v) {
            std::u32string kind;
            std::vector<std::u32string> lines = viewLines(items[i].full(), kind);
            if (kind == U"binary (hex)") continue;
            ++n;
            out += U"---- " + upper(fromW(items[i].full())) + U" ----\n";
            if (!words.empty()) {
                // the lines Explore found, with one line around each
                int last = -10;
                for (int j = 0; j < (int)lines.size(); ++j) {
                    if (!lineHits(lines[j])) continue;
                    for (int c = std::max({0, last + 1, j - 1}); c <= std::min((int)lines.size() - 1, j + 1); ++c) out += lines[c] + U"\n";
                    last = j + 1;
                }
            } else {
                for (const auto& l : lines) out += l + U"\n";
            }
            out += U"\n";
        }
        if (!n) {
            say(U("Nothing to gather: those are not text files."));
            return;
        }
        A.newDoc();
        Editor& e = E();
        e.insertText(out);
        e.docHome(false);
        say(U("Gathered ") + itou(n) + U(" file(s) into a new document.  F4 on it, or another look, edits it."));
    }
    void launch() {
        if (sel < 0 || sel >= (int)items.size()) return;
        const FileItem& f = items[sel];
        if (f.isDir) {
            enter();
            return;
        }
        std::wstring p = f.full(), x = extOf(p);
        static const wchar_t* text[] = {L".txt", L".doc", L".rtf", L".docx", L".bas", L".c", L".h", L".cpp", L".pas", L".bat",
                                        L".ini", L".cfg", L".md", L".log", L".asm", L".me", L".1st", L".dot", nullptr};
        for (int i = 0; text[i]; ++i)
            if (x == text[i]) {
                std::wstring err;
                if (!A.open(p, 0, err)) {
                    error(err);
                    return;
                }
                A.switchTheme(TH_NE);
                return;
            }
        A.openWithShell(p);
        say(U("Launched ") + fromW(f.name));
    }

    // ---------------------------------------------------------------- the menu
    void openMenu() {
        menuOn = true;
        menuSel = 0;
    }
    void menuKey(const Key& k) {
        eatChar = true;
        switch (k.vk) {
            case VK_ESCAPE: menuOn = false; return;
            case VK_LEFT: menuSel = (menuSel + kMenuN - 1) % kMenuN; return;
            case VK_RIGHT: menuSel = (menuSel + 1) % kMenuN; return;
            case VK_HOME: menuSel = 0; return;
            case VK_END: menuSel = kMenuN - 1; return;
            case VK_RETURN: menuRun(); return;
            default: eatChar = false; return;
        }
    }
    void menuRun() {
        menuOn = false;
        std::vector<int> v = chosen();
        auto names = [&]() {
            return v.size() == 1 ? fromW(items[v[0]].name) : itou((long long)v.size()) + U" files";
        };
        switch (menuSel) {
            case 0:
            case 1: {
                if (v.empty()) return;
                bool move = menuSel == 1;
                ask(U(move ? "Move " : "Copy ") + names() + U(" to: "), fromW(dir), [this, v, move](const std::u32string& t) {
                    std::wstring to = toW(t);
                    if (!isDir(to)) {
                        error(L"Not a directory: " + to);
                        return;
                    }
                    int ok = 0;
                    for (int i : v) {
                        std::wstring src = items[i].full(), dst = joinP(to, items[i].name);
                        if (src == dst) continue;
                        if (move ? renameFileW(src, dst) : copyFileW(src, dst)) ++ok;
                    }
                    say(itou(ok) + U(move ? " file(s) moved." : " file(s) copied."));
                    if (move && !exploring) reread();
                });
                return;
            }
            case 2:
                if (v.empty()) return;
                askYN(U("Erase ") + names() + U(" (Y/N)? "), [this, v](bool y) {
                    if (!y) return;
                    int ok = 0;
                    for (int i : v)
                        if (deleteFileW(items[i].full())) ++ok;
                    say(itou(ok) + U(" file(s) erased."));
                    if (exploring) {
                        for (int j = (int)v.size() - 1; j >= 0; --j) items.erase(items.begin() + v[j]);
                        sel = std::min(sel, (int)items.size() - 1);
                        loadView();
                    } else {
                        reread();
                    }
                });
                return;
            case 3: {
                if (sel < 0 || sel >= (int)items.size() || items[sel].name == L"..") return;
                std::wstring from = items[sel].full(), d = items[sel].dir;
                ask(U("New name: "), fromW(items[sel].name), [this, from, d](const std::u32string& t) {
                    if (t.empty()) return;
                    if (!renameFileW(from, joinP(d, toW(t)))) error(L"Can't rename " + from);
                    else if (!exploring) reread(toW(t));
                });
                return;
            }
            case 4:
                ask(U("Make directory: "), U(""), [this](const std::u32string& t) {
                    if (t.empty()) return;
                    if (!CreateDirectoryW(joinP(dir, toW(t)).c_str(), nullptr)) error(L"Can't make the directory " + toW(t));
                    else if (!exploring) reread(toW(t));
                });
                return;
            case 5:
                ask(U("Show the files matching: "), fromW(mask), [this](const std::u32string& t) {
                    mask = t.empty() ? L"*" : toW(t);
                    if (!exploring) reread();
                });
                return;
            case 6:
                askKey(U("Sort by  N)ame  E)xtension  S)ize  D)ate: "), [this](char32_t c) {
                    int s = c == U'E' ? 1 : c == U'S' ? 2 : c == U'D' ? 3 : c == U'N' ? 0 : -1;
                    if (s < 0) return;
                    sortBy = s;
                    std::wstring keep = sel >= 0 && sel < (int)items.size() ? items[sel].name : L"";
                    if (!exploring) reread(keep);
                });
                return;
            case 7:
                ask(U("Directory: "), fromW(dir), [this](const std::u32string& t) {
                    if (exploring) leaveExplore();
                    chdir(toW(t));
                });
                return;
            case 8: A.quit(); return;
        }
    }

    void fkey(int n, const Key& k) {
        switch (n) {
            case 1: help = true; break;
            case 2: explore(); break;
            case 3: gather(); break;
            case 4: launch(); break;
            case 5: zoom = !zoom; break;
            case 6: toggleMark(); break;
            case 7: menuSel = 6; menuRun(); break;
            case 8: menuSel = 5; menuRun(); break;
            case 9: menuSel = 7; menuRun(); break;
            case 10: openMenu(); break;
        }
    }

    // ---------------------------------------------------------------- drawing
    void drawTitle(Screen& s) {
        s.fill(0, 0, W, 1, U' ', cTitle);
        s.text(1, 0, "MAGELLAN", cTitleHi);
        std::u32string where = exploring ? U"Explore: " + wordsText + U"   under " + upper(fromW(dir))
                                         : upper(fromW(joinP(dir, mask == L"*" ? L"*.*" : mask)));
        s.text(12, 0, where, cTitle, W - 32);
        std::time_t t = std::time(nullptr);
        std::tm* lt = std::localtime(&t);
        char b[32] = "";
        if (lt) std::strftime(b, sizeof b, "%d-%b-%y  %I:%M %p", lt);
        s.text(W - (int)std::strlen(b) - 1, 0, b, cTitle);
        s.fill(0, 1, W, 1, U' ', cText);
        s.text(1, 1, msg, cInfo, W - 2);
    }
    void drawMenu(Screen& s) {
        s.fill(0, 0, W, 2, U' ', cText);
        int x = 1;
        for (int i = 0; i < kMenuN; ++i) {
            menuX[i] = x;
            std::u32string n = U(kMenu[i].name);
            s.text(x, 0, n, i == menuSel ? cSel : AT(WHITE, BLUE));
            x += (int)n.size() + 2;
        }
        s.text(1, 1, kMenu[menuSel].help, cInfo, W - 2);
        s.text(W - 6, 0, "MENU", cTitle);
    }
    void drawList(Screen& s, int x, int y, int w, int h) {
        s.box(x, y, w, h, viewFocus ? cFrame : cFrameAct, !viewFocus);
        std::u32string t = exploring ? U" Explore " : U" Files ";
        s.text(x + 2, y, t, cHead);
        listY0 = y + 1;
        listRows = std::max(1, h - 2);
        if (sel < listTop) listTop = sel;
        if (sel >= listTop + listRows) listTop = sel - listRows + 1;
        listTop = std::max(0, listTop);
        int best = 1;
        for (const FileItem& f : items) best = std::max(best, f.score);
        for (int r = 0; r < listRows; ++r) {
            int i = listTop + r;
            if (i >= (int)items.size()) break;
            const FileItem& f = items[i];
            bool on = i == sel;
            uint8_t a = on ? (viewFocus ? cSelDim : (f.marked ? cMarkSel : cSel)) : f.marked ? cMark : f.isDir ? cDir : cText;
            int yy = listY0 + r;
            s.fill(x + 1, yy, w - 2, 1, U' ', a);
            if (f.marked) s.put(x + 1, yy, 0x25BA, a);
            std::u32string nm = f.isDir ? (f.name == L".." ? U".." : U"\\" + upper(fromW(f.name))) : upper(fromW(f.name));
            int nw = w - 13;
            s.text(x + 2, yy, nm, a, nw);
            if (exploring) {
                int bars = std::max(1, f.score * 8 / best);
                for (int b = 0; b < bars; ++b) s.put(x + w - 10 + b, yy, 0x2588, on ? (uint8_t)((a & 0xF0) | BLUE) : cBar);
            } else if (!f.isDir) {
                std::u32string sz = f.size >= 10000000ull ? itou((long long)(f.size >> 20)) + U"M" : itou((long long)f.size);
                s.text(x + w - 2 - (int)sz.size(), yy, sz, a);
            } else if (f.name != L"..") {
                s.text(x + w - 7, yy, "<DIR>", a);
            }
        }
        if (exploring && !ex.done) {
            std::u32string st = U" searching... ";
            s.text(x + 2, y + h - 1, st, cHead, w - 4);
        }
    }
    void drawViewer(Screen& s, int x, int y, int w, int h) {
        bool act = viewFocus || zoom;
        s.box(x, y, w, h, act ? cFrameAct : cFrame, act);
        std::u32string t = U" View";
        if (!vPath.empty()) t += U": " + upper(fromW(fileNameOf(vPath)));
        if (!vKind.empty()) t += U"  (" + vKind + U")";
        t += U" ";
        s.text(x + 2, y, t, cHead, w - 4);
        viewRows = std::max(1, h - 2);
        int cw = w - 2;
        for (int r = 0; r < viewRows; ++r) {
            int i = vTop + r;
            if (i >= (int)vLines.size()) break;
            const std::u32string& l = vLines[i];
            int yy = y + 1 + r;
            if ((int)l.size() > vLeft) s.text(x + 1, yy, l.substr(vLeft), cText, cw);
            // the explored words lit up
            if (!words.empty()) {
                std::u32string ll = lowerU(l);
                for (const auto& wd : words)
                    for (size_t a = ll.find(wd); a != std::u32string::npos; a = ll.find(wd, a + 1))
                        for (size_t c = 0; c < wd.size(); ++c) {
                            int cx = (int)(a + c) - vLeft;
                            if (cx >= 0 && cx < cw) s.attr(x + 1 + cx, yy, cHit);
                        }
            }
        }
        if (!vLines.empty()) {
            char b[40];
            std::snprintf(b, sizeof b, " %d/%d ", std::min(vTop + 1, (int)vLines.size()), (int)vLines.size());
            s.text(x + w - 2 - (int)std::strlen(b), y + h - 1, b, cHead);
        }
    }
    void drawInfo(Screen& s, int y) {
        s.fill(0, y, W, 1, U' ', cText);
        int nf = 0, nm = 0;
        unsigned long long bytes = 0, mb = 0;
        for (const FileItem& f : items) {
            if (f.isDir) continue;
            ++nf;
            bytes += f.size;
            if (f.marked) {
                ++nm;
                mb += f.size;
            }
        }
        std::u32string l;
        if (exploring) {
            int files;
            {
                std::lock_guard<std::mutex> g(ex.mu);
                files = ex.files;
            }
            l = U" " + itou(nf) + U" matching of " + itou(files) + U" files read" + (ex.done ? U"" : U" ...");
        } else {
            l = U" " + itou(nf) + U" files  " + commas(bytes) + U" bytes";
        }
        if (nm) l += U"    " + itou(nm) + U" marked  " + commas(mb) + U" bytes";
        s.text(0, y, l, cInfo, W);
        if (exploring && sel >= 0 && sel < (int)items.size()) {
            std::u32string d = U"in " + upper(fromW(items[sel].dir)) + U"  ";
            int dx = std::max((int)l.size() + 2, W - 22 - (int)d.size());
            s.text(dx, y, d, cHead, std::max(0, W - 22 - dx));
        }
        if (sel >= 0 && sel < (int)items.size() && !items[sel].isDir && items[sel].mtime) {
            std::u32string d = fmtFileTime(items[sel].mtime, false);
            s.text(W - (int)d.size() - 1, y, d, cInfo);
        }
    }
    void drawKeys(Screen& s) {
        static const char* top[] = {"Help", "Explore", "Gather", "Launch", "Zoom", "Mark", "Sort", "Filter", "Dir", "Menu"};
        for (int r = 0; r < 2; ++r) s.fill(0, H - 2 + r, W, 1, U' ', AT(BLACK, BLACK));
        int slot = W / 10;
        for (int i = 0; i < 10; ++i) {
            int x = i * slot;
            std::u32string n = U"F" + itou(i + 1);
            s.text(x, H - 2, n, cKeyNum);
            s.fill(x + (int)n.size(), H - 2, slot - (int)n.size() - 1, 1, U' ', cKeyText);
            s.text(x + (int)n.size() + 1, H - 2, top[i], cKeyText, slot - (int)n.size() - 2);
        }
        std::u32string hint = viewFocus || zoom ? U" Viewer: \x18\x19 PgUp PgDn scroll  \x1B\x1A sideways  Ctrl+N/P next/prev match  Tab files  Esc back"
                                                : U" Files: \x18\x19 move  Space mark  Enter open/zoom  Backspace up  Tab viewer  / menu  letter: jump";
        s.text(0, H - 1, hint, AT(LIGHTGRAY, BLACK), W);
    }
    void drawHelp(Screen& s) {
        static const char* lines[] = {
            "LOTUS MAGELLAN - keys",
            "",
            "F2  Explore    find files by the words in them (best matches first)",
            "F3  Gather     the marked files - or Explore's lines - into a new document",
            "F4  Launch     open the file with its program (text: the Norton Editor look)",
            "F5  Zoom       the viewer full screen (Enter, double-click)",
            "F6  Mark       mark / unmark a file (Space, Ins)",
            "F7  Sort  F8 Filter  F9 Directory  F10 or /  the command menu",
            "",
            "Tab            between the file list and the viewer",
            "Ctrl+N Ctrl+P  next / previous explored word in the viewer",
            "Backspace      the parent directory     Esc  back from Explore / Zoom",
            "",
            "Ctrl+Shift+F1 shows RetroWrite's page about Magellan.  Any key closes this.",
        };
        int n = (int)(sizeof(lines) / sizeof(lines[0]));
        int w = 74, h = n + 2;
        int x = std::max(0, (W - w) / 2), y = std::max(0, (H - h) / 2);
        s.fill(x, y, w, h, U' ', AT(WHITE, CYAN));
        s.box(x, y, w, h, AT(WHITE, CYAN), true);
        s.shadow(x, y, w, h);
        for (int i = 0; i < n; ++i) s.text(x + 2, y + 1 + i, lines[i], i == 0 ? AT(YELLOW, CYAN) : AT(BLACK, CYAN), w - 4);
    }
};

}  // namespace

Theme* makeMagellanTheme(App& a) { return new MagellanTheme(a); }
