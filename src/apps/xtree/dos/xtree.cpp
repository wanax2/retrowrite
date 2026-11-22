// xtree.cpp - XTree Gold (Executive Systems, 1985 / 1989): the disk as a directory tree.
//
// The top of the screen is the tree of the logged disk, the bottom a window of the current
// directory's files, the right side the statistics (disk space, the files matching the filespec,
// the tagged ones, the current directory). Commands are single letters, listed on the two lines
// at the bottom; Enter goes from the tree into a full file window and back.
//
//   Tree      Available  Delete (an empty directory)  Filespec  Log disk  Makedir  Print
//             Rename  Showall (every file on the disk in one list)  Tag / Untag (the
//             directory's files; Ctrl+T / Ctrl+U the whole branch)  Volume  eXecute  Quit
//             + logs one level more, * the whole branch, - collapses it
//   Files     Attributes  Copy  Delete  Edit  Filespec  Move  Print  Rename  Tag  Untag
//             View (text, or hex for binary files)  eXecute  Quit;  Ctrl+ the tagged files
//             Alt+S sort by name / extension / date / size
//
// Deleted files go to the Recycle Bin.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstdio>
#include "look.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string commas(unsigned long long v) {
    std::string s = std::to_string(v);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, ",");
    return s;
}
std::u32string padR(std::u32string s, int w) {
    if (w <= 0) return U"";
    if ((int)s.size() > w) s.resize(w);
    return s + std::u32string(w - s.size(), U' ');
}
std::string padL(std::string s, int w) {
    if ((int)s.size() >= w) return s;
    return std::string(w - s.size(), ' ') + s;
}
// *.TXT, A*.*, *.* - DOS wildcards, any case; a list separated by spaces or ;
bool wild(const std::wstring& name, const std::wstring& pat) {
    std::wstring n, p;
    for (wchar_t c : name) n += (wchar_t)towupper(c);
    for (wchar_t c : pat) p += (wchar_t)towupper(c);
    if (p == L"*.*" || p == L"*") return true;
    // "*.*" style patterns on names without a dot: a dot in the pattern may match the end
    std::function<bool(size_t, size_t)> m = [&](size_t i, size_t j) -> bool {
        if (j == p.size()) return i == n.size();
        if (p[j] == L'*') return m(i, j + 1) || (i < n.size() && m(i + 1, j));
        if (p[j] == L'.' && i == n.size() && j + 1 < p.size() && p[j + 1] == L'*') return m(i, j + 2);
        if (i < n.size() && (p[j] == L'?' || p[j] == n[i])) return m(i + 1, j + 1);
        return false;
    };
    return m(0, 0);
}
bool wildList(const std::wstring& name, const std::wstring& pats) {
    std::wstring cur;
    bool any = false;
    for (size_t i = 0; i <= pats.size(); ++i) {
        if (i == pats.size() || pats[i] == L' ' || pats[i] == L';' || pats[i] == L',') {
            if (!cur.empty()) {
                any = true;
                if (wild(name, cur)) return true;
            }
            cur.clear();
        } else cur += pats[i];
    }
    return !any;
}

struct FileEnt {
    std::wstring name;
    unsigned long long size = 0;
    FILETIME mtime{};
    DWORD attr = 0;
    bool tagged = false;
};
struct Node {
    std::wstring name;            // the directory's own name ("C:\" for a root)
    Node* parent = nullptr;
    std::vector<std::unique_ptr<Node>> kids;
    std::vector<FileEnt> files;
    bool scanned = false;         // kids and files read
    bool open = true;             // shown expanded
    bool denied = false;
    std::wstring path() const {
        if (!parent) return name;
        std::wstring p = parent->path();
        if (!p.empty() && p.back() != L'\\') p += L'\\';
        return p + name;
    }
};

struct State {
    std::unique_ptr<Node> root;
    std::wstring spec = L"*.*";
    int sortBy = 0;   // 0 name, 1 extension, 2 date, 3 size
};
State& ST() {
    static State s;
    return s;
}

class XTreeTheme : public LookBase {
public:
    explicit XTreeTheme(App& a) : LookBase(a), S(ST()) {
        if (!S.root) {
            std::wstring start = A.cwd();
            if (start.empty()) start = L"C:\\";
            logDisk(start);
        }
    }
    const wchar_t* name() const override { return L"XTree"; }
    bool idle() const override { return pr.type == Prompt::NONE && mode == M_TREE; }
    bool requestClose() override {
        exitCheck();
        return false;
    }

private:
    State& S;
    enum Mode { M_TREE, M_FILES, M_SHOWALL, M_VIEW, M_HELP };
    int mode = M_TREE, helpFrom = M_TREE;
    std::vector<Node*> vis;           // the tree as shown
    int tsel = 0, ttop = 0;
    Node* cur = nullptr;
    // file window
    int fsel = 0, ftop = 0;
    struct FRef {
        Node* dir;
        int idx;
    };
    std::vector<FRef> flist;          // the files shown (current directory, or Showall)
    // viewer
    std::vector<std::u32string> vlines;
    int vtop = 0;
    bool vhex = false;
    std::wstring vpath;

    const uint8_t cBg = AT(WHITE, BLUE), cLine = AT(LIGHTCYAN, BLUE), cSel = AT(BLUE, LIGHTGRAY), cHot = AT(YELLOW, BLUE),
                  cDim = AT(LIGHTGRAY, BLUE), cTag = AT(LIGHTGREEN, BLUE), cHead = AT(YELLOW, BLUE), cMsg = AT(WHITE, RED);

    // ============================================================ the disk
    static bool skipName(const wchar_t* n) { return n[0] == L'.' && (n[1] == 0 || (n[1] == L'.' && n[2] == 0)); }
    void scan(Node* n) {
        std::wstring p = n->path();
        if (p.back() != L'\\') p += L'\\';
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileExW((p + L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        n->kids.clear();
        n->files.clear();
        n->scanned = true;
        if (h == INVALID_HANDLE_VALUE) {
            n->denied = GetLastError() == ERROR_ACCESS_DENIED;
            return;
        }
        do {
            if (skipName(fd.cFileName)) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;   // junctions loop
                auto k = std::make_unique<Node>();
                k->name = fd.cFileName;
                k->parent = n;
                k->open = false;
                n->kids.push_back(std::move(k));
            } else {
                FileEnt f;
                f.name = fd.cFileName;
                f.size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                f.mtime = fd.ftLastWriteTime;
                f.attr = fd.dwFileAttributes;
                n->files.push_back(f);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        std::sort(n->kids.begin(), n->kids.end(), [](const std::unique_ptr<Node>& a, const std::unique_ptr<Node>& b) {
            return _wcsicmp(a->name.c_str(), b->name.c_str()) < 0;
        });
        sortFiles(n);
    }
    void sortFiles(Node* n) {
        int by = S.sortBy;
        std::stable_sort(n->files.begin(), n->files.end(), [by](const FileEnt& a, const FileEnt& b) {
            if (by == 1) {
                int c = _wcsicmp(extOf(a.name).c_str(), extOf(b.name).c_str());
                if (c) return c < 0;
            } else if (by == 2) {
                int c = CompareFileTime(&a.mtime, &b.mtime);
                if (c) return c > 0;
            } else if (by == 3) {
                if (a.size != b.size) return a.size > b.size;
            }
            return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
        });
    }
    // read a branch `depth` levels down (-1 all of it, up to a limit)
    int scanBranch(Node* n, int depth, int budget) {
        if (!n->scanned) {
            scan(n);
            --budget;
        }
        if (depth == 0) return budget;
        for (auto& k : n->kids) {
            if (budget <= 0) break;
            k->open = depth != 1;
            budget = scanBranch(k.get(), depth < 0 ? -1 : depth - 1, budget);
        }
        n->open = true;
        return budget;
    }
    void logDisk(const std::wstring& start) {
        std::wstring p = start;
        if (p.size() == 2 && p[1] == L':') p += L'\\';
        DWORD a = GetFileAttributesW(p.c_str());
        if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
            error("Path not found");
            return;
        }
        // log from the drive's root, reading down to the starting directory
        std::wstring rootName = p.substr(0, 3);
        S.root = std::make_unique<Node>();
        S.root->name = rootName;
        scanBranch(S.root.get(), 1, 400);
        Node* n = S.root.get();
        std::wstring rest = p.size() > 3 ? p.substr(3) : L"";
        size_t i = 0;
        while (i < rest.size()) {
            size_t j = rest.find(L'\\', i);
            std::wstring part = rest.substr(i, j == std::wstring::npos ? std::wstring::npos : j - i);
            i = j == std::wstring::npos ? rest.size() : j + 1;
            if (part.empty()) continue;
            Node* next = nullptr;
            for (auto& k : n->kids)
                if (_wcsicmp(k->name.c_str(), part.c_str()) == 0) next = k.get();
            if (!next) break;
            n->open = true;
            n = next;
            scanBranch(n, 1, 400);
        }
        n->open = true;
        cur = n;
        rebuild();
        for (int k = 0; k < (int)vis.size(); ++k)
            if (vis[k] == n) tsel = k;
        mode = M_TREE;
    }
    void rebuild() {
        Node* keep = cur;
        vis.clear();
        std::function<void(Node*)> walk = [&](Node* n) {
            vis.push_back(n);
            if (n->open)
                for (auto& k : n->kids) walk(k.get());
        };
        if (S.root) walk(S.root.get());
        tsel = 0;
        for (int k = 0; k < (int)vis.size(); ++k)
            if (vis[k] == keep) tsel = k;
        cur = vis.empty() ? nullptr : vis[tsel];
    }
    void selectNode(Node* n) {
        for (Node* p = n->parent; p; p = p->parent) p->open = true;
        cur = n;
        rebuild();
    }
    // the files of the current directory that match the filespec
    void listFiles(Node* n) {
        flist.clear();
        if (!n) return;
        if (!n->scanned) scan(n);
        for (int i = 0; i < (int)n->files.size(); ++i)
            if (wildList(n->files[i].name, S.spec)) flist.push_back({n, i});
        fsel = std::clamp(fsel, 0, std::max(0, (int)flist.size() - 1));
    }
    void listAll() {
        flist.clear();
        std::function<void(Node*)> walk = [&](Node* n) {
            for (int i = 0; i < (int)n->files.size(); ++i)
                if (wildList(n->files[i].name, S.spec)) flist.push_back({n, i});
            for (auto& k : n->kids)
                if (k->scanned) walk(k.get());
        };
        if (S.root) walk(S.root.get());
        int by = S.sortBy;
        std::stable_sort(flist.begin(), flist.end(), [by](const FRef& a, const FRef& b) {
            const FileEnt &x = a.dir->files[a.idx], &y = b.dir->files[b.idx];
            if (by == 3 && x.size != y.size) return x.size > y.size;
            if (by == 2) {
                int c = CompareFileTime(&x.mtime, &y.mtime);
                if (c) return c > 0;
            }
            return _wcsicmp(x.name.c_str(), y.name.c_str()) < 0;
        });
    }
    FileEnt* curFile() {
        if (flist.empty()) return nullptr;
        FRef& r = flist[std::clamp(fsel, 0, (int)flist.size() - 1)];
        return &r.dir->files[r.idx];
    }
    std::wstring fullOf(const FRef& r) {
        std::wstring p = r.dir->path();
        if (p.back() != L'\\') p += L'\\';
        return p + r.dir->files[r.idx].name;
    }
    std::vector<FRef> tagged() {
        std::vector<FRef> v;
        for (auto& r : flist)
            if (r.dir->files[r.idx].tagged) v.push_back(r);
        return v;
    }
    void refresh(Node* n) {
        // re-read one directory, keeping the tags of files that are still there
        std::vector<std::wstring> tags;
        for (auto& f : n->files)
            if (f.tagged) tags.push_back(f.name);
        std::vector<std::unique_ptr<Node>> oldKids;
        oldKids.swap(n->kids);
        scan(n);
        for (auto& f : n->files)
            for (auto& t : tags)
                if (_wcsicmp(f.name.c_str(), t.c_str()) == 0) f.tagged = true;
        // keep already-read subtrees
        for (auto& k : n->kids)
            for (auto& o : oldKids)
                if (o && _wcsicmp(o->name.c_str(), k->name.c_str()) == 0) {
                    o->parent = n;
                    k = std::move(o);
                    break;
                }
        rebuild();
        if (mode == M_FILES || mode == M_TREE) listFiles(cur);
    }
    Node* nodeFor(const std::wstring& path) {
        if (!S.root) return nullptr;
        std::wstring p = path;
        while (p.size() > 3 && p.back() == L'\\') p.pop_back();
        std::function<Node*(Node*)> f = [&](Node* n) -> Node* {
            if (_wcsicmp(n->path().c_str(), p.c_str()) == 0) return n;
            for (auto& k : n->kids) {
                std::wstring kp = k->path();
                if (_wcsnicmp(p.c_str(), kp.c_str(), kp.size()) == 0)
                    if (Node* r = f(k.get())) return r;
            }
            return nullptr;
        };
        return f(S.root.get());
    }

    // statistics
    struct Stats {
        unsigned long long files = 0, bytes = 0, mfiles = 0, mbytes = 0, tfiles = 0, tbytes = 0;
        int dirs = 0;
    };
    Stats stats() {
        Stats s;
        std::function<void(Node*)> walk = [&](Node* n) {
            ++s.dirs;
            for (auto& f : n->files) {
                ++s.files;
                s.bytes += f.size;
                if (wildList(f.name, S.spec)) {
                    ++s.mfiles;
                    s.mbytes += f.size;
                }
                if (f.tagged) {
                    ++s.tfiles;
                    s.tbytes += f.size;
                }
            }
            for (auto& k : n->kids)
                if (k->scanned) walk(k.get());
        };
        if (S.root) walk(S.root.get());
        return s;
    }

    // ============================================================ drawing
public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.clear(cBg);
        s.curOn = false;
        if (mode == M_VIEW) {
            drawView(s);
            return;
        }
        if (mode == M_HELP) {
            drawHelp(s);
            return;
        }
        if (!cur) rebuild();
        // the path line
        std::u32string path = U("Path: ") + fromW(mode == M_SHOWALL ? (flist.empty() ? L"" : flist[fsel].dir->path()) : cur ? cur->path() : L"");
        s.text(0, 0, path, AT(WHITE, BLUE), W - 22);
        s.text(W - 20, 0, fromW(A.dateTime(true, false) + L" " + A.dateTime(false, true)), AT(WHITE, BLUE), 20);
        int sx = W - 26;   // the statistics panel
        int bottom = H - 4;
        int split = mode == M_TREE ? std::max(5, (bottom - 1) * 3 / 5) : 1;
        // frame
        s.box(0, 1, W, bottom, cLine, false);
        s.put(sx, 1, 0x252C, cLine);
        for (int y = 2; y < bottom; ++y) s.put(sx, y, 0x2502, cLine);
        s.put(sx, bottom, 0x2534, cLine);
        if (mode == M_TREE) {
            s.fill(1, split, sx - 1, 1, 0x2500, cLine);
            s.put(0, split, 0x251C, cLine);
            s.put(sx, split, 0x2524, cLine);
            drawTree(s, 2, split - 1);
            listFiles(cur);
            drawFiles(s, split + 1, bottom - 1, false);
        } else {
            drawFiles(s, 2, bottom - 1, true);
        }
        drawStats(s, sx + 1, 2, bottom - 1);
        drawCommands(s);
        if (!msg.empty()) {
            s.fill(0, H - 3, W, 1, U' ', cMsg);
            s.text(1, H - 3, fitMsg(msg, W - 2), cMsg, W - 2);
        }
        if (pr.type != Prompt::NONE) {
            s.fill(0, H - 3, W, 1, U' ', AT(WHITE, BLUE));
            drawPrompt(s, 1, H - 3, cHot, AT(WHITE, BLUE), W - 2);
        }
    }

private:
    void drawTree(Screen& s, int y0, int y1) {
        int rows = y1 - y0 + 1, w = W - 27;
        tsel = std::clamp(tsel, 0, std::max(0, (int)vis.size() - 1));
        if (tsel < ttop) ttop = tsel;
        if (tsel >= ttop + rows) ttop = tsel - rows + 1;
        for (int r = 0; r < rows && ttop + r < (int)vis.size(); ++r) {
            Node* n = vis[ttop + r];
            // the lines: for each ancestor, │ if it has later siblings
            std::u32string pre;
            std::vector<Node*> chain;
            for (Node* p = n; p->parent; p = p->parent) chain.push_back(p);
            for (int i = (int)chain.size() - 1; i >= 0; --i) {
                Node* c = chain[i];
                bool last = c->parent->kids.back().get() == c;
                if (i == 0) pre += last ? U"\u2514\u2500\u2500" : U"\u251C\u2500\u2500";
                else pre += last ? U"   " : U"\u2502  ";
            }
            bool on = ttop + r == tsel;
            int x = s.text(2, y0 + r, pre, cLine, w);
            std::u32string nm = fromW(n->name);
            if (n->scanned && !n->kids.empty() && !n->open) nm += U" \u25BA";   // collapsed
            if (!n->scanned) nm += U" +";   // not logged yet
            uint8_t at = on ? cSel : n->denied ? cDim : cBg;
            s.text(2 + x, y0 + r, nm, at, std::max(0, w - x));
        }
    }
    std::u32string fileCell(const FileEnt& f, int w) {
        std::u32string n = fromW(f.name);
        return padR(n, w);
    }
    void drawFiles(Screen& s, int y0, int y1, bool full) {
        int rows = std::max(1, y1 - y0 + 1), w = W - 27;
        int cellW = full ? 0 : 24;
        if (full) {
            // one file per line with size, date and attributes
            fsel = std::clamp(fsel, 0, std::max(0, (int)flist.size() - 1));
            if (fsel < ftop) ftop = fsel;
            if (fsel >= ftop + rows) ftop = fsel - rows + 1;
            for (int r = 0; r < rows && ftop + r < (int)flist.size(); ++r) {
                const FRef& fr = flist[ftop + r];
                const FileEnt& f = fr.dir->files[fr.idx];
                bool on = ftop + r == fsel;
                SYSTEMTIME st;
                FILETIME lt;
                FileTimeToLocalFileTime(&f.mtime, &lt);
                FileTimeToSystemTime(&lt, &st);
                char date[32];
                std::snprintf(date, sizeof date, "%2d-%02d-%02d %2d:%02d%c", st.wMonth, st.wDay, st.wYear % 100,
                              st.wHour % 12 ? st.wHour % 12 : 12, st.wMinute, st.wHour < 12 ? 'a' : 'p');
                std::string at;
                at += f.attr & FILE_ATTRIBUTE_READONLY ? 'r' : '.';
                at += f.attr & FILE_ATTRIBUTE_HIDDEN ? 'h' : '.';
                at += f.attr & FILE_ATTRIBUTE_SYSTEM ? 's' : '.';
                at += f.attr & FILE_ATTRIBUTE_ARCHIVE ? 'a' : '.';
                int nameW = std::max(12, w - 40);
                std::u32string line = padR(fromW(f.name), nameW) + U8(padL(commas(f.size), 13) + "  " + date + "  " + at);
                if (mode == M_SHOWALL) {
                    int pw = std::max(8, w - 2 - nameW - 15);
                    std::u32string dp = fromW(fr.dir->path());
                    if ((int)dp.size() > pw) dp = U"..." + dp.substr(dp.size() - (pw - 3));
                    nameW = std::max(12, std::min(nameW, 24));
                    pw = std::max(8, w - 2 - nameW - 15);
                    dp = fromW(fr.dir->path());
                    if ((int)dp.size() > pw) dp = U"..." + dp.substr(dp.size() - (pw - 3));
                    line = padR(fromW(f.name), nameW) + U8(padL(commas(f.size), 13)) + U"  " + dp;
                }
                s.put(1, y0 + r, f.tagged ? U'\u2666' : U' ', cTag);
                s.text(2, y0 + r, line, on ? cSel : f.tagged ? cTag : cBg, w - 2);
            }
            if (flist.empty()) s.text(3, y0, U"No files!", cDim);
            return;
        }
        // the small window: names in columns
        int cols = std::max(1, (w - 2) / cellW);
        for (int i = 0; i < (int)flist.size() && i / cols < rows; ++i) {
            const FileEnt& f = flist[i].dir->files[flist[i].idx];
            int x = 2 + (i % cols) * cellW, y = y0 + i / cols;
            s.put(x - 1, y, f.tagged ? U'\u2666' : U' ', cTag);
            s.text(x, y, fileCell(f, cellW - 2), f.tagged ? cTag : cDim);
        }
        if (flist.empty()) s.text(3, y0, U"No files!", cDim);
    }
    void drawStats(Screen& s, int x, int y0, int y1) {
        Stats st = stats();
        ULARGE_INTEGER freeB{}, total{};
        std::wstring root = S.root ? S.root->name : L"C:\\";
        GetDiskFreeSpaceExW(root.c_str(), &freeB, &total, nullptr);
        wchar_t vol[64] = L"";
        GetVolumeInformationW(root.c_str(), vol, 64, nullptr, nullptr, nullptr, nullptr, 0);
        int y = y0, w = 24;
        auto head = [&](const std::string& t) { s.text(x + 1, y++, U8(t), cHead, w); };
        auto line = [&](const std::string& l, const std::string& v) {
            s.text(x + 1, y++, U8("  " + l + padL(v, w - 3 - (int)l.size())), cBg, w);
        };
        head("FILE  " + wToUtf8(S.spec));
        head("DISK  " + wToUtf8(root.substr(0, 2)) + wToUtf8(vol[0] ? std::wstring(L" ") + vol : L""));
        line("Available", "");
        line("Bytes", commas(freeB.QuadPart));
        if (y < y1) head("DISK Statistics");
        if (y < y1) line("Total", "");
        if (y < y1) line("Files", commas(st.files));
        if (y < y1) line("Bytes", commas(st.bytes));
        if (y < y1) line("Matching", "");
        if (y < y1) line("Files", commas(st.mfiles));
        if (y < y1) line("Bytes", commas(st.mbytes));
        if (y < y1) line("Tagged", "");
        if (y < y1) line("Files", commas(st.tfiles));
        if (y < y1) line("Bytes", commas(st.tbytes));
        Node* d = mode == M_SHOWALL && !flist.empty() ? flist[fsel].dir : cur;
        if (d && y + 2 <= y1) {
            head(mode == M_TREE ? "Current Directory" : "Current File");
            std::string nm = wToUtf8(mode == M_TREE ? d->name : (curFile() ? curFile()->name : L""));
            s.text(x + 3, y++, U8(nm), cBg, w - 3);
            unsigned long long b = 0;
            if (mode == M_TREE)
                for (auto& f : d->files) b += f.size;
            else if (curFile()) b = curFile()->size;
            line("Bytes", commas(b));
        }
    }
    void drawCommands(Screen& s) {
        int y = H - 2;
        s.fill(0, y, W, 2, U' ', cBg);
        auto put = [&](int yy, const char* label, const char* cmds) {
            int x = s.text(0, yy, label, cHead);
            // capital letters are the command keys
            for (const char* p = cmds; *p; ++p, ++x) s.put(x, yy, (char32_t)(unsigned char)*p, (*p >= 'A' && *p <= 'Z') ? cHot : cBg);
        };
        if (mode == M_TREE) {
            put(y, "DIR      ", "Available Delete Filespec Log Makedir Print Rename Showall Tag Untag");
            put(y + 1, "COMMANDS ", "Volume eXecute Quit  ^Tag ^Untag  + * - branch  \x11\xD9 files  F1 help");
        } else if (mode == M_FILES || mode == M_SHOWALL) {
            put(y, mode == M_SHOWALL ? "SHOWALL  " : "FILE     ",
                "Attributes Copy Delete Edit Filespec Move Print Rename Tag Untag View");
            put(y + 1, "COMMANDS ", "eXecute Quit  ^ tagged files  Alt+S sort  \x11\xD9 tree  F1 help");
        }
        // the arrows of the enter key drawn properly
        for (int x = 0; x < W; ++x) {
            Cell* c = s.at(x, y + 1);
            if (c && c->ch == 0x11) c->ch = 0x25C4;
            if (c && c->ch == 0xD9) c->ch = 0x2518;
        }
    }
    void drawView(Screen& s) {
        s.fill(0, 0, W, 1, U' ', cSel);
        s.text(1, 0, U("VIEW ") + fromW(vpath) + (vhex ? U("  (hex)") : U("")), cSel, W - 2);
        int rows = H - 2;
        vtop = std::clamp(vtop, 0, std::max(0, (int)vlines.size() - rows));
        for (int r = 0; r < rows && vtop + r < (int)vlines.size(); ++r) s.text(0, 1 + r, vlines[vtop + r], cBg, W);
        s.fill(0, H - 1, W, 1, U' ', cBg);
        s.text(1, H - 1, U"\u2191\u2193 PgUp PgDn Home End scroll   H hex/text   Esc returns", cHead, W - 2);
    }
    void drawHelp(Screen& s) {
        static const char* lines[] = {
            "XTREE HELP",
            "",
            "In the directory tree:",
            "  \x18\x19 PgUp PgDn Home End  move;  Enter  the directory's files in a full window",
            "  A  Available disk space        D  Delete an empty directory",
            "  F  Filespec (*.TXT *.DOC)      L  Log another disk or directory",
            "  M  Make a subdirectory         P  Print the tree",
            "  R  Rename the directory        S  Showall: every logged file in one list",
            "  T / U  Tag / untag the directory's files;  Ctrl+T / Ctrl+U the whole branch",
            "  V  Volume label                X  eXecute a command      Q  Quit",
            "  +  log one more level   *  log the whole branch   -  collapse",
            "",
            "In a file window:",
            "  A  Attributes (+r -h +a ...)   C  Copy     D  Delete (to the Recycle Bin)",
            "  E  Edit (opens it in RetroWrite)            F  Filespec",
            "  M  Move    P  Print    R  Rename    T / U  Tag / untag",
            "  V  View (text, or hex for binary files)     X  eXecute (open it)",
            "  Ctrl+A/C/D/M/R/T/U  the same for all the tagged files",
            "  Alt+S  sort by name, extension, date or size",
            "",
            "Press any key to return.",
        };
        int n = (int)(sizeof lines / sizeof *lines);
        for (int i = 0; i < n && 1 + i < H; ++i) {
            std::u32string l = U8(lines[i]);
            for (auto& c : l) {
                if (c == 0x18) c = 0x2191;
                if (c == 0x19) c = 0x2193;
            }
            s.text(2, 1 + i, l, i == 0 ? cHead : cBg, W - 4);
        }
    }

    // ============================================================ commands
    void treeCommand(char32_t c, bool ctrl) {
        Node* n = cur;
        if (!n) return;
        if (ctrl) {
            if (c == U'T' || c == U'U') {
                bool on = c == U'T';
                int count = 0;
                std::function<void(Node*)> walk = [&](Node* d) {
                    if (!d->scanned) scan(d);
                    for (auto& f : d->files)
                        if (wildList(f.name, S.spec)) {
                            f.tagged = on;
                            ++count;
                        }
                    for (auto& k : d->kids) walk(k.get());
                };
                walk(n);
                rebuild();
                say(U8(std::to_string(count) + (on ? " files tagged" : " files untagged")));
            }
            return;
        }
        switch (c) {
            case U'A': {
                ULARGE_INTEGER fr{}, tot{};
                GetDiskFreeSpaceExW(n->path().c_str(), &fr, &tot, nullptr);
                say(U8("Available: " + commas(fr.QuadPart) + " bytes of " + commas(tot.QuadPart)));
                break;
            }
            case U'D':
                if (!n->parent) {
                    error("Can't delete the root directory");
                    break;
                }
                if (!n->scanned) scan(n);
                if (!n->files.empty() || !n->kids.empty()) {
                    error("Directory not empty");
                    break;
                }
                askYN(U("Delete this directory? (Y/N) "), [this, n](bool y) {
                    if (!y) return;
                    if (!RemoveDirectoryW(n->path().c_str())) {
                        error("Can't delete the directory");
                        return;
                    }
                    Node* p = n->parent;
                    cur = p;
                    for (auto it = p->kids.begin(); it != p->kids.end(); ++it)
                        if (it->get() == n) {
                            p->kids.erase(it);
                            break;
                        }
                    rebuild();
                });
                break;
            case U'F': filespec(); break;
            case U'L':
                ask(U("Log disk or path: "), fromW(n->path()), [this](const std::u32string& v) {
                    std::wstring p = toW(v);
                    if (p.size() == 1) p += L":\\";
                    logDisk(A.fullPath(p));
                });
                break;
            case U'M':
                ask(U("Make directory: "), U"", [this, n](const std::u32string& v) {
                    if (v.empty()) return;
                    std::wstring p = n->path();
                    if (p.back() != L'\\') p += L'\\';
                    p += toW(v);
                    if (!CreateDirectoryW(p.c_str(), nullptr)) {
                        error("Can't make the directory");
                        return;
                    }
                    refresh(n);
                    n->open = true;
                    rebuild();
                });
                break;
            case U'P': printTree(); break;
            case U'R':
                if (!n->parent) break;
                ask(U("Rename directory to: "), fromW(n->name), [this, n](const std::u32string& v) {
                    if (v.empty()) return;
                    std::wstring to = n->parent->path();
                    if (to.back() != L'\\') to += L'\\';
                    to += toW(v);
                    if (!MoveFileW(n->path().c_str(), to.c_str())) {
                        error("Can't rename the directory");
                        return;
                    }
                    n->name = toW(v);
                    rebuild();
                });
                break;
            case U'S':
                listAll();
                fsel = ftop = 0;
                mode = M_SHOWALL;
                break;
            case U'T':
            case U'U': {
                if (!n->scanned) scan(n);
                int k = 0;
                for (auto& f : n->files)
                    if (wildList(f.name, S.spec)) {
                        f.tagged = c == U'T';
                        ++k;
                    }
                say(U8(std::to_string(k) + (c == U'T' ? " files tagged" : " files untagged")));
                break;
            }
            case U'V': {
                wchar_t vol[64] = L"";
                DWORD serial = 0;
                GetVolumeInformationW(S.root->name.c_str(), vol, 64, &serial, nullptr, nullptr, nullptr, 0);
                char b[32];
                std::snprintf(b, sizeof b, "%04X-%04X", (unsigned)(serial >> 16), (unsigned)(serial & 0xFFFF));
                say(U("Volume ") + (vol[0] ? fromW(vol) : U("(no label)")) + U("   Serial number ") + U8(b));
                break;
            }
            case U'X':
                ask(U("eXecute: "), U"", [this, n](const std::u32string& v) {
                    if (v.empty()) return;
                    SetCurrentDirectoryW(n->path().c_str());
                    A.runCommand(toW(v));
                });
                break;
            case U'Q': exitCheck(); break;
            case U'+':
                scanBranch(n, 1, 2000);
                n->open = true;
                rebuild();
                break;
            case U'*': {
                int left = scanBranch(n, -1, 5000);
                std::function<void(Node*)> open = [&](Node* d) {
                    d->open = true;
                    for (auto& k : d->kids)
                        if (k->scanned) open(k.get());
                };
                open(n);
                rebuild();
                if (left <= 0) say(U("Branch partly logged (5,000 directories) - * again for more"));
                break;
            }
            case U'-':
                n->open = false;
                rebuild();
                break;
        }
    }
    void filespec() {
        ask(U("New file specification: "), fromW(S.spec), [this](const std::u32string& v) {
            S.spec = v.empty() ? L"*.*" : toW(v);
            fsel = 0;
            if (mode == M_SHOWALL) listAll();
            else listFiles(cur);
        });
    }
    void printTree() {
        std::u32string t = U("Directory tree of ") + fromW(S.root->name) + U"\n\n";
        std::function<void(Node*, std::u32string)> walk = [&](Node* n, std::u32string pre) {
            for (size_t i = 0; i < n->kids.size(); ++i) {
                bool last = i + 1 == n->kids.size();
                t += pre + (last ? U"\u2514\u2500\u2500" : U"\u251C\u2500\u2500") + fromW(n->kids[i]->name) + U"\n";
                if (n->kids[i]->scanned) walk(n->kids[i].get(), pre + (last ? U"   " : U"\u2502  "));
            }
        };
        walk(cur ? cur : S.root.get(), U"");
        printText(t);
    }
    void printText(const std::u32string& t) {
        Editor* e = A.newDoc();
        e->insertText(t);
        e->doc->dirty = false;
        std::wstring err;
        if (!A.print(*e, 0, 0, true, err) && !err.empty()) error(err);
        A.closeDoc(A.curEd);
    }
    // a file command on the current file, or (ctrl) the tagged ones
    void fileCommand(char32_t c, bool ctrl) {
        std::vector<FRef> set;
        if (ctrl) {
            set = tagged();
            if (set.empty() && c != U'T' && c != U'U') {
                error("No files tagged");
                return;
            }
        } else if (!flist.empty()) set.push_back(flist[fsel]);
        if (set.empty() && c != U'F' && c != U'Q') return;
        switch (c) {
            case U'A':
                ask(U("Attributes (+r -r +h -h +s -s +a -a): "), U"", [this, set](const std::u32string& v) {
                    for (auto& r : set) {
                        std::wstring p = fullOf(r);
                        DWORD a = GetFileAttributesW(p.c_str());
                        for (size_t i = 0; i + 1 < v.size(); ++i) {
                            if (v[i] != U'+' && v[i] != U'-') continue;
                            DWORD bit = 0;
                            switch (upc(v[i + 1])) {
                                case U'R': bit = FILE_ATTRIBUTE_READONLY; break;
                                case U'H': bit = FILE_ATTRIBUTE_HIDDEN; break;
                                case U'S': bit = FILE_ATTRIBUTE_SYSTEM; break;
                                case U'A': bit = FILE_ATTRIBUTE_ARCHIVE; break;
                            }
                            if (v[i] == U'+') a |= bit;
                            else a &= ~bit;
                        }
                        if (SetFileAttributesW(p.c_str(), a)) r.dir->files[r.idx].attr = a;
                    }
                });
                break;
            case U'C':
            case U'M': {
                bool move = c == U'M';
                std::u32string def = set.size() == 1 ? fromW(set[0].dir->files[set[0].idx].name) : U"*.*";
                ask(U(move ? "Move as: " : "Copy as: "), def, [this, set, move](const std::u32string& as) {
                    std::wstring defDir = set[0].dir->path();
                    ask(U("To: "), fromW(defDir), [this, set, move, as](const std::u32string& to) {
                        copyMove(set, toW(as), A.fullPath(toW(to)), move);
                    });
                });
                break;
            }
            case U'D':
                askYN(U8(set.size() == 1 ? "Delete this file? (Y/N) " : "Delete " + std::to_string(set.size()) + " tagged files? (Y/N) "),
                      [this, set](bool y) {
                          if (!y) return;
                          std::wstring list;
                          for (auto& r : set) list += fullOf(r) + L'\0';
                          list += L'\0';
                          SHFILEOPSTRUCTW op{};
                          op.wFunc = FO_DELETE;
                          op.pFrom = list.c_str();
                          op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
                          int rc = SHFileOperationW(&op);
                          std::vector<Node*> dirs;
                          for (auto& r : set)
                              if (std::find(dirs.begin(), dirs.end(), r.dir) == dirs.end()) dirs.push_back(r.dir);
                          for (Node* d : dirs) refresh(d);
                          if (mode == M_SHOWALL) listAll();
                          if (rc) error("Some files could not be deleted");
                      });
                break;
            case U'E': {
                std::wstring err;
                if (!A.open(fullOf(set[0]), 0, err)) error(err);
                else say(U("Opened in RetroWrite - Ctrl+Shift+L picks a word processor look to edit it"));
                break;
            }
            case U'F': filespec(); break;
            case U'P': {
                std::u32string t;
                for (auto& r : set) {
                    std::string bytes;
                    FILE* f = _wfopen(fullOf(r).c_str(), L"rb");
                    if (!f) continue;
                    char buf[65536];
                    size_t k;
                    while ((k = std::fread(buf, 1, sizeof buf, f)) > 0 && bytes.size() < 4000000) bytes.append(buf, k);
                    std::fclose(f);
                    bool valid = false;
                    std::u32string u = fromUtf8(bytes, &valid);
                    if (!valid) {
                        u.clear();
                        for (unsigned char ch : bytes) u += (char32_t)ch;
                    }
                    t += u;
                    if (set.size() > 1) t += U"\f";
                }
                printText(t);
                break;
            }
            case U'R':
                if (set.size() > 1) {
                    error("Rename one file at a time");
                    break;
                }
                ask(U("Rename to: "), fromW(set[0].dir->files[set[0].idx].name), [this, set](const std::u32string& v) {
                    if (v.empty()) return;
                    std::wstring to = set[0].dir->path();
                    if (to.back() != L'\\') to += L'\\';
                    to += toW(v);
                    if (!MoveFileW(fullOf(set[0]).c_str(), to.c_str())) {
                        error("Can't rename the file");
                        return;
                    }
                    set[0].dir->files[set[0].idx].name = toW(v);
                });
                break;
            case U'T':
            case U'U':
                if (ctrl)
                    for (auto& r : flist) r.dir->files[r.idx].tagged = c == U'T';
                else {
                    set[0].dir->files[set[0].idx].tagged = c == U'T';
                    if (fsel < (int)flist.size() - 1) ++fsel;
                }
                break;
            case U'V': view(fullOf(set[0])); break;
            case U'X': A.openWithShell(fullOf(set[0])); break;
            case U'Q': exitCheck(); break;
        }
    }
    void copyMove(const std::vector<FRef>& set, const std::wstring& as, const std::wstring& to, bool move) {
        DWORD a = GetFileAttributesW(to.c_str());
        if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
            error("Destination is not a directory");
            return;
        }
        int ok = 0, bad = 0;
        std::vector<Node*> dirs;
        for (auto& r : set) {
            std::wstring name = r.dir->files[r.idx].name;
            // "as" with wildcards keeps the name (or applies *.BAK style extensions)
            std::wstring target = as;
            if (target.find_first_of(L"*?") != std::wstring::npos) {
                std::wstring base = name, ext;
                size_t dot = name.rfind(L'.');
                if (dot != std::wstring::npos) {
                    base = name.substr(0, dot);
                    ext = name.substr(dot + 1);
                }
                std::wstring pb = as, pe = L"*";
                size_t pd = as.rfind(L'.');
                if (pd != std::wstring::npos) {
                    pb = as.substr(0, pd);
                    pe = as.substr(pd + 1);
                }
                std::wstring nb = pb == L"*" ? base : pb, ne = pe == L"*" ? ext : pe;
                target = ne.empty() ? nb : nb + L"." + ne;
            }
            std::wstring dst = to;
            if (dst.back() != L'\\') dst += L'\\';
            dst += target;
            std::wstring src = fullOf(r);
            if (_wcsicmp(src.c_str(), dst.c_str()) == 0) {
                ++bad;
                continue;
            }
            BOOL done = move ? MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_COPY_ALLOWED) : CopyFileW(src.c_str(), dst.c_str(), TRUE);
            if (done) {
                ++ok;
                if (std::find(dirs.begin(), dirs.end(), r.dir) == dirs.end()) dirs.push_back(r.dir);
                r.dir->files[r.idx].tagged = false;
            } else ++bad;
        }
        if (Node* d = nodeFor(to)) dirs.push_back(d);
        if (move)
            for (Node* d : dirs) refresh(d);
        else if (Node* d = nodeFor(to)) refresh(d);
        if (mode == M_SHOWALL) listAll();
        say(U8(std::to_string(ok) + (move ? " moved" : " copied") + (bad ? ", " + std::to_string(bad) + " not (already there?)" : "")));
    }
    void view(const std::wstring& p) {
        std::string bytes;
        FILE* f = _wfopen(p.c_str(), L"rb");
        if (!f) {
            error("Can't read the file");
            return;
        }
        char buf[65536];
        size_t k;
        while ((k = std::fread(buf, 1, sizeof buf, f)) > 0 && bytes.size() < 8000000) bytes.append(buf, k);
        std::fclose(f);
        int ctl = 0;
        for (size_t i = 0; i < bytes.size() && i < 4096; ++i) {
            unsigned char c = bytes[i];
            if (c < 9 || (c > 13 && c < 32 && c != 26)) ++ctl;
        }
        vhex = ctl > 8;
        vpath = p;
        vview = bytes;
        layoutView();
        vtop = 0;
        mode = M_VIEW;
    }
    std::string vview;
    int viewFrom = M_FILES;
    void layoutView() {
        vlines.clear();
        if (vhex) {
            for (size_t o = 0; o < vview.size(); o += 16) {
                char b[16];
                std::snprintf(b, sizeof b, "%08X  ", (unsigned)o);
                std::u32string l = U8(b);
                std::u32string asc;
                for (size_t i = 0; i < 16; ++i) {
                    if (o + i < vview.size()) {
                        unsigned char c = vview[o + i];
                        char h[4];
                        std::snprintf(h, sizeof h, "%02X ", c);
                        l += U8(h);
                        asc += c >= 32 && c < 127 ? (char32_t)c : U'.';
                    } else l += U"   ";
                    if (i == 7) l += U" ";
                }
                vlines.push_back(l + U" " + asc);
            }
            return;
        }
        bool valid = false;
        std::u32string u = fromUtf8(vview, &valid);
        if (!valid) {
            u.clear();
            for (unsigned char c : vview) u += (char32_t)c;
        }
        std::u32string line;
        for (char32_t c : u) {
            if (c == U'\n') {
                vlines.push_back(line);
                line.clear();
            } else if (c == U'\r') continue;
            else if (c == U'\t') line += std::u32string(8 - line.size() % 8, U' ');
            else line += c;
        }
        vlines.push_back(line);
    }

    // ============================================================ keys
public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU || k.vk == VK_CAPITAL) return;
        eatChar = false;
        if (promptKey(k)) return;
        msg.clear();
        if (mode == M_HELP) {
            eatChar = true;
            mode = helpFrom;
            return;
        }
        if (k.vk == FK(1)) {
            helpFrom = mode;
            mode = M_HELP;
            return;
        }
        if (mode == M_VIEW) {
            int rows = H - 2;
            switch (k.vk) {
                case VK_ESCAPE:
                case VK_RETURN: eatChar = true; mode = viewFrom; return;
                case VK_UP: --vtop; return;
                case VK_DOWN: ++vtop; return;
                case VK_PRIOR: vtop -= rows; return;
                case VK_NEXT: vtop += rows; return;
                case VK_HOME: vtop = 0; return;
                case VK_END: vtop = (int)vlines.size(); return;
                case 'H':
                    eatChar = true;
                    vhex = !vhex;
                    layoutView();
                    return;
            }
            return;
        }
        if (mode == M_TREE) {
            int rows = std::max(3, (H - 5) * 3 / 5 - 2);
            int n = (int)vis.size();
            auto go = [&](int i) {
                tsel = std::clamp(i, 0, std::max(0, n - 1));
                if (n) cur = vis[tsel];
                fsel = 0;
            };
            switch (k.vk) {
                case VK_UP: go(tsel - 1); return;
                case VK_DOWN: go(tsel + 1); return;
                case VK_PRIOR: go(tsel - rows); return;
                case VK_NEXT: go(tsel + rows); return;
                case VK_HOME: go(0); return;
                case VK_END: go(n - 1); return;
                case VK_LEFT:
                    // to the parent
                    if (cur && cur->parent) {
                        Node* p = cur->parent;
                        selectNode(p);
                    }
                    return;
                case VK_RIGHT:
                    if (cur) {
                        if (!cur->scanned) scan(cur);
                        if (!cur->kids.empty()) {
                            cur->open = true;
                            for (auto& kk : cur->kids)
                                if (!kk->scanned) scan(kk.get());
                            selectNode(cur->kids[0].get());
                        }
                    }
                    return;
                case VK_RETURN:
                    eatChar = true;
                    listFiles(cur);
                    fsel = ftop = 0;
                    mode = M_FILES;
                    return;
                case VK_ESCAPE: eatChar = true; return;
                case VK_ADD: eatChar = true; treeCommand(U'+', false); return;
                case VK_SUBTRACT: eatChar = true; treeCommand(U'-', false); return;
                case VK_MULTIPLY: eatChar = true; treeCommand(U'*', false); return;
            }
            if (k.ctrl && !k.alt && (k.vk == 'T' || k.vk == 'U')) {
                eatChar = true;
                treeCommand((char32_t)k.vk, true);
            }
            return;
        }
        // file windows
        int rows = H - 6, n = (int)flist.size();
        switch (k.vk) {
            case VK_UP: fsel = std::max(0, fsel - 1); return;
            case VK_DOWN: fsel = std::min(std::max(0, n - 1), fsel + 1); return;
            case VK_PRIOR: fsel = std::max(0, fsel - rows); return;
            case VK_NEXT: fsel = std::min(std::max(0, n - 1), fsel + rows); return;
            case VK_HOME: fsel = 0; return;
            case VK_END: fsel = std::max(0, n - 1); return;
            case VK_RETURN:
            case VK_ESCAPE:
                eatChar = true;
                if (mode == M_SHOWALL && k.vk == VK_RETURN && !flist.empty()) selectNode(flist[fsel].dir);
                mode = M_TREE;
                return;
        }
        if (k.alt && k.vk == 'S') {
            eatChar = true;
            askKey(U("Sort by: N name, E extension, D date, S size? "), [this](char32_t c) {
                int by = c == U'E' ? 1 : c == U'D' ? 2 : c == U'S' ? 3 : c == U'N' ? 0 : -1;
                if (by < 0) return;
                S.sortBy = by;
                std::function<void(Node*)> walk = [&](Node* d) {
                    sortFiles(d);
                    for (auto& kk : d->kids)
                        if (kk->scanned) walk(kk.get());
                };
                walk(S.root.get());
                if (mode == M_SHOWALL) listAll();
                else listFiles(cur);
            });
            return;
        }
        if (k.ctrl && !k.alt && k.vk >= 'A' && k.vk <= 'Z') {
            eatChar = true;
            fileCommand((char32_t)k.vk, true);
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (c < 32) return;
        c = upc(c);
        if (mode == M_TREE) treeCommand(c, false);
        else if (mode == M_FILES || mode == M_SHOWALL) {
            if (c == U'V') viewFrom = mode;
            fileCommand(c, false);
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        if (mode == M_TREE) {
            int split = std::max(5, (H - 5) * 3 / 5);
            int r = y - 2;
            if (y >= 2 && y < split && ttop + r < (int)vis.size()) {
                tsel = ttop + r;
                cur = vis[tsel];
                if (ev == ME_DBL) {
                    listFiles(cur);
                    fsel = ftop = 0;
                    mode = M_FILES;
                }
            }
        } else if (mode == M_FILES || mode == M_SHOWALL) {
            int r = y - 2;
            if (y >= 2 && ftop + r < (int)flist.size()) {
                fsel = ftop + r;
                if (ev == ME_DBL) view(fullOf(flist[fsel]));
            }
        }
        (void)x;
    }
    void onWheel(int lines) override {
        if (mode == M_TREE) {
            tsel = std::clamp(tsel - lines, 0, std::max(0, (int)vis.size() - 1));
            if (!vis.empty()) cur = vis[tsel];
        } else if (mode == M_VIEW) vtop -= lines * 3;
        else fsel = std::clamp(fsel - lines, 0, std::max(0, (int)flist.size() - 1));
    }
};

}  // namespace

Theme* makeXTreeTheme(App& a) { return new XTreeTheme(a); }
