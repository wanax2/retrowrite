// edlin.cpp - Edlin, the MS-DOS line editor (1981; this follows the MS-DOS 5.0 version): a
// scrolling console with the "*" prompt and its one-letter commands on line numbers and ranges
// (L list, P page, I insert, D delete, S search, R replace, C copy, M move, T transfer, E end,
// Q quit, ? help); typing a line number edits that line, with F3 copying the old text.
// After E or Q a pretend DOS prompt takes "EDLIN file", "DIR" and "CLS".
#include <windows.h>
#include <deque>
#include "look.h"

using namespace look;

namespace {

const char* kEdlinHelp[] = {
    "Edit line                   line#",
    "Append                      [#lines]A",
    "Copy                        [startline],[endline],toline[,times]C",
    "Delete                      [startline][,endline]D",
    "End (save file)             E",
    "Insert                      [line]I",
    "List                        [startline][,endline]L",
    "Move                        [startline],[endline],tolineM",
    "Page                        [startline][,endline]P",
    "Quit (throw away changes)   Q",
    "Replace                     [startline][,endline][?]R[oldtext][CTRL+Znewtext]",
    "Search                      [startline][,endline][?]S[text]",
    "Transfer                    [toline]T[drive:][path]filename",
    "Write                       [#lines]W",
    nullptr,
};

class EdlinTheme : public LookBase {
public:
    explicit EdlinTheme(App& a) : LookBase(a) {
        if (A.ed().doc->path.empty() && lineCount() == 0) {
            out(U("New file"));
        } else {
            out(U("End of input file"));
        }
        mode = M_CMD;
    }
    const wchar_t* name() const override { return L"Edlin"; }
    bool idle() const override { return mode == M_CMD || mode == M_DOS; }

    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        if (!msg.empty()) {
            out(msg);
            msg.clear();
        }
        s.clear(AT(LIGHTGRAY, BLACK));
        std::u32string in = prompt() + input;
        // the input line wraps like a console line
        std::vector<std::u32string> rows;
        int from = std::max(0, (int)log.size() - H);
        for (int i = from; i < (int)log.size(); ++i) wrapInto(rows, log[i]);
        size_t inStart = rows.size();
        wrapInto(rows, in);
        int first = std::max(0, (int)rows.size() - H);
        for (int r = first; r < (int)rows.size(); ++r) s.text(0, r - first, rows[r], AT(LIGHTGRAY, BLACK), W);
        int pos = (int)prompt().size() + icur;
        int cy = (int)inStart + pos / W - first, cx = pos % W;
        s.curX = cx;
        s.curY = std::clamp(cy, 0, H - 1);
        s.curOn = true;
        s.curBlock = insertOn;
    }

    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        eatChar = false;
        if (k.ctrl && !k.alt && k.vk == 'C') {  // Ctrl+C: cancel the line / end insert mode
            eatChar = true;
            out(prompt() + input + U("^C"));
            input.clear();
            icur = 0;
            if (mode == M_INSERT || mode == M_EDIT || mode == M_ASK) mode = M_CMD;
            if (mode == M_INSERT) mode = M_CMD;
            return;
        }
        if (k.ctrl && !k.alt && k.vk == 'Z') {  // ^Z separates old and new text in R
            eatChar = true;
            typeIn(U'\x1A');
            return;
        }
        if (k.ctrl && !k.alt && k.vk == 'V') {
            eatChar = true;
            std::u32string t = A.clipboardText();
            size_t nl = t.find_first_of(U"\r\n");
            if (nl != std::u32string::npos) t.resize(nl);
            for (char32_t c : t) typeIn(c);
            return;
        }
        switch (k.vk) {
            case VK_RETURN: eatChar = true; enter(); return;
            case VK_BACK:
                eatChar = true;
                if (icur > 0) {
                    input.erase(--icur, 1);
                    tpos = std::max(0, tpos - 1);
                }
                return;
            case VK_DELETE:
                if (icur < (int)input.size()) input.erase(icur, 1);
                ++tpos;  // DOS: Del skips a template character
                return;
            case VK_LEFT: if (icur > 0) --icur; return;
            case VK_RIGHT:
                if (icur < (int)input.size()) ++icur;
                else if (tpos < (int)tmpl.size()) {  // like F1: one template character
                    input += tmpl[tpos++];
                    icur = (int)input.size();
                }
                return;
            case VK_HOME: icur = 0; return;
            case VK_END: icur = (int)input.size(); return;
            case VK_INSERT: insertOn = !insertOn; return;
            case VK_ESCAPE:  // DOS: cancel what was typed on this line
                eatChar = true;
                out(prompt() + input + U("\\"));
                input.clear();
                icur = 0;
                tpos = 0;
                return;
            case VK_UP: {  // recall earlier commands (a convenience DOSKEY offered)
                if (mode != M_CMD && mode != M_DOS) return;
                if (hist.empty()) return;
                histAt = std::max(0, (histAt < 0 ? (int)hist.size() : histAt) - 1);
                input = hist[histAt];
                icur = (int)input.size();
                return;
            }
            case VK_DOWN:
                if ((mode != M_CMD && mode != M_DOS) || histAt < 0) return;
                if (++histAt >= (int)hist.size()) {
                    histAt = -1;
                    input.clear();
                } else input = hist[histAt];
                icur = (int)input.size();
                return;
            default: break;
        }
        if (!k.ctrl && !k.alt && k.vk >= FK(1) && k.vk <= FK(5)) {
            int f = k.vk - FK(1) + 1;
            if (f == 1 && tpos < (int)tmpl.size()) input.insert(input.begin() + icur++, tmpl[tpos++]);
            if (f == 3)  // the rest of the template
                while (tpos < (int)tmpl.size()) {
                    input.insert(input.begin() + icur++, tmpl[tpos++]);
                }
            return;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (c < 32) return;
        typeIn(c);
    }
    bool requestClose() override {
        if (A.ed().doc->dirty && mode != M_DOS) {
            out(prompt() + input);
            input.clear();
            icur = 0;
            ask1(U("Abort edit (Y/N)? "), [this](bool y) {
                if (y) {
                    A.ed().doc->dirty = false;
                    exitCheck();
                }
            });
            return false;
        }
        exitCheck();
        return false;
    }

private:
    enum Mode { M_CMD, M_EDIT, M_INSERT, M_ASK, M_DOS } mode = M_CMD;
    std::deque<std::u32string> log;
    std::u32string input, tmpl;
    int icur = 0, tpos = 0;
    bool insertOn = false;
    int cur = 1;              // current line (1-based)
    int editLine = 0, insLine = 0;
    bool firstPage = true;
    std::u32string lastSearch;
    std::function<void(bool)> onAsk;
    std::u32string askText;
    std::vector<std::u32string> hist;
    int histAt = -1;
    // a pending S? / R? walk
    struct Walk {
        bool replace = false;
        int line = 0, last = 0;
        std::u32string from, to;
    } walk;

    void out(const std::u32string& s) {
        log.push_back(s);
        while (log.size() > 1000) log.pop_front();
    }
    void wrapInto(std::vector<std::u32string>& rows, const std::u32string& s) const {
        std::u32string t;
        for (char32_t c : s) {
            if (c == U'\t') {
                do t += U' ';
                while (t.size() % 8);
            } else if (c == U'\x1A') t += U"^Z";
            else t += c;
        }
        if (t.empty()) {
            rows.push_back(t);
            return;
        }
        for (size_t i = 0; i < t.size(); i += (size_t)W) rows.push_back(t.substr(i, (size_t)W));
    }
    std::u32string prompt() const {
        switch (mode) {
            case M_EDIT:
            case M_INSERT: return lineLabel(mode == M_EDIT ? editLine : insLine) + U("*");
            case M_ASK: return askText;
            case M_DOS: return fromW(A.cwd()) + U(">");
            default: return U("*");
        }
    }
    static std::u32string lineLabel(int n) {
        std::u32string s = itou(n);
        while (s.size() < 8) s = U" " + s;
        return s + U":";
    }
    void typeIn(char32_t c) {
        if (mode == M_ASK) {
            char32_t u = upc(c);
            if (u != U'Y' && u != U'N') return;
            out(askText + std::u32string(1, u));
            mode = M_CMD;
            auto f = onAsk;
            onAsk = nullptr;
            if (f) f(u == U'Y');
            return;
        }
        if (!insertOn || icur >= (int)input.size()) {
            if (icur < (int)input.size()) input[icur] = c;
            else input += c;
        } else input.insert(input.begin() + icur, c);
        ++icur;
        ++tpos;
    }
    void ask1(const std::u32string& q, std::function<void(bool)> f) {
        askText = q;
        onAsk = std::move(f);
        mode = M_ASK;
    }

    // ---------------------------------------------------------------- the document as lines
    Editor& Ed() { return A.ed(); }
    int lineCount() {
        Editor& e = A.ed();
        int n = (int)e.doc->paras.size();
        if (n == 1 && e.doc->paras[0].t.empty()) return 0;
        return n;
    }
    std::u32string lineText(int i) {  // 1-based
        Editor& e = Ed();
        std::u32string s;
        if (i < 1 || i > (int)e.doc->paras.size()) return s;
        for (const Ch& c : e.doc->paras[i - 1].t) s += c.c;
        return s;
    }
    int lineLen(int i) { return (int)Ed().doc->paras[i - 1].t.size(); }
    void setLine(int i, const std::u32string& t) {
        Editor& e = Ed();
        e.moveTo(Pos{i - 1, 0}, false);
        e.moveTo(Pos{i - 1, lineLen(i)}, true);
        if (e.hasSel()) e.deleteSel();
        e.endSel();
        if (!t.empty()) e.insertText(t);
    }
    void insertLines(int at, const std::vector<std::u32string>& ls) {  // before line at (1-based)
        if (ls.empty()) return;
        Editor& e = Ed();
        std::u32string joined;
        for (size_t i = 0; i < ls.size(); ++i) joined += (i ? U"\n" : U"") + ls[i];
        int n = lineCount();
        e.endSel();
        if (n == 0) {
            e.moveTo(Pos{0, 0}, false);
            e.insertText(joined);
        } else if (at <= n) {
            e.moveTo(Pos{at - 1, 0}, false);
            e.insertText(joined + U"\n");
        } else {
            e.moveTo(Pos{n - 1, lineLen(n)}, false);
            e.insertText(U"\n" + joined);
        }
    }
    void deleteLines(int a, int b) {
        Editor& e = Ed();
        int n = lineCount();
        if (n == 0) return;
        a = std::max(1, a);
        b = std::min(n, b);
        if (a > b) return;
        e.endSel();
        if (b < n) {
            e.moveTo(Pos{a - 1, 0}, false);
            e.moveTo(Pos{b, 0}, true);
        } else if (a > 1) {
            e.moveTo(Pos{a - 2, lineLen(a - 1)}, false);
            e.moveTo(Pos{b - 1, lineLen(b)}, true);
        } else {
            e.moveTo(Pos{0, 0}, false);
            e.moveTo(Pos{b - 1, lineLen(b)}, true);
        }
        if (e.hasSel()) e.deleteSel();
        e.endSel();
    }
    void listLine(int i, bool isCur) {
        std::u32string l = itou(i);
        while (l.size() < 8) l = U" " + l;
        out(l + U":" + (isCur ? U"*" : U" ") + lineText(i));
    }

    // ---------------------------------------------------------------- parsing
    // a line number: n, ., #, +n, -n ; empty -> def; returns false on an error
    bool lineNum(const std::u32string& t, size_t& i, int def, int& v, bool& given) {
        while (i < t.size() && t[i] == U' ') ++i;
        given = false;
        v = def;
        if (i >= t.size()) return true;
        char32_t c = t[i];
        if (c == U'.') {
            v = cur;
            ++i;
            given = true;
        } else if (c == U'#') {
            v = lineCount() + 1;
            ++i;
            given = true;
        } else if (c == U'+' || c == U'-') {
            ++i;
            int n = 0;
            bool digits = false;
            while (i < t.size() && t[i] >= U'0' && t[i] <= U'9') {
                n = n * 10 + (int)(t[i++] - U'0');
                digits = true;
            }
            if (!digits) return false;
            v = c == U'+' ? cur + n : cur - n;
            given = true;
        } else if (c >= U'0' && c <= U'9') {
            int n = 0;
            while (i < t.size() && t[i] >= U'0' && t[i] <= U'9') n = n * 10 + (int)(t[i++] - U'0');
            v = n;
            given = true;
        }
        while (i < t.size() && t[i] == U' ') ++i;
        return true;
    }
    void entryError() { out(U("Entry error")); }

    void enter() {
        std::u32string line = input;
        out(prompt() + input);
        input.clear();
        icur = 0;
        tpos = 0;
        switch (mode) {
            case M_EDIT: {
                if (!line.empty()) setLine(editLine, line);
                cur = editLine;
                mode = M_CMD;
                tmpl.clear();
                return;
            }
            case M_INSERT: {
                insertLines(insLine, {line});
                ++insLine;
                cur = insLine;
                return;
            }
            case M_DOS: dosCommand(line); return;
            case M_ASK: return;
            default: break;
        }
        if (!line.empty()) {
            hist.push_back(line);
            if (hist.size() > 50) hist.erase(hist.begin());
        }
        histAt = -1;
        command(line);
    }

    void command(const std::u32string& t) {
        size_t i = 0;
        int a, b, c, d;
        bool ga, gb, gc, gd;
        if (!lineNum(t, i, cur, a, ga)) return entryError();
        b = a;
        gb = false;
        c = d = 0;
        gc = gd = false;
        if (i < t.size() && t[i] == U',') {
            ++i;
            if (!lineNum(t, i, a, b, gb)) return entryError();
            if (i < t.size() && t[i] == U',') {
                ++i;
                if (!lineNum(t, i, 0, c, gc)) return entryError();
                if (i < t.size() && t[i] == U',') {
                    ++i;
                    if (!lineNum(t, i, 1, d, gd)) return entryError();
                }
            }
        }
        bool query = false;
        if (i < t.size() && t[i] == U'?') {
            query = true;
            ++i;
        }
        if (query && i >= t.size() && !ga) {  // "?" alone: the command summary
            for (int k = 0; kEdlinHelp[k]; ++k) out(U(kEdlinHelp[k]));
            return;
        }
        if (i >= t.size()) {  // just a line number: edit it
            if (!ga) {
                // an empty command edits the line after the current one
                a = cur + 1;
            }
            int n = lineCount();
            if (a > n) {
                if (!ga) return;
                return;  // past the end: nothing
            }
            if (a < 1) return entryError();
            editLine = a;
            tmpl = lineText(a);
            listLine(a, true);
            mode = M_EDIT;
            return;
        }
        char32_t cmd = upc(t[i]);
        std::u32string rest = t.substr(i + 1);
        int n = lineCount();
        switch (cmd) {
            case U'L': {
                int from = ga ? a : std::max(1, cur - 11);
                int to = gb ? b : from + 22;
                for (int k = std::max(1, from); k <= std::min(n, to); ++k) listLine(k, k == cur);
                return;
            }
            case U'P': {
                int from = ga ? a : (firstPage ? 1 : cur + 1);
                int to = gb ? b : from + 22;
                firstPage = false;
                int last = 0;
                for (int k = std::max(1, from); k <= std::min(n, to); ++k) {
                    listLine(k, false);
                    last = k;
                }
                if (last) cur = last;
                return;
            }
            case U'I': {
                int at = ga ? a : cur;
                at = std::clamp(at, 1, n + 1);
                insLine = at;
                mode = M_INSERT;
                return;
            }
            case U'D': {
                int from = ga ? a : cur, to = gb ? b : from;
                if (from > to || from < 1) return entryError();
                deleteLines(from, to);
                cur = std::min(from, std::max(1, lineCount()));
                return;
            }
            case U'S':
            case U'R': {
                int from = ga ? a : cur + 1, to = gb ? b : n;
                walk = Walk{};
                walk.replace = cmd == U'R';
                std::u32string text = rest;
                if (walk.replace) {
                    size_t z = text.find(U'\x1A');
                    walk.from = z == std::u32string::npos ? text : text.substr(0, z);
                    walk.to = z == std::u32string::npos ? U"" : text.substr(z + 1);
                    if (walk.from.empty()) walk.from = lastSearch;
                } else walk.from = text.empty() ? lastSearch : text;
                if (walk.from.empty()) return entryError();
                lastSearch = walk.from;
                walk.line = std::max(1, from);
                walk.last = std::min(n, to);
                walkNext(query, false);
                return;
            }
            case U'C':
            case U'M': {
                if (!gc) return entryError();
                int from = ga ? a : cur, to = gb ? b : from, at = c, times = gd ? d : 1;
                if (from < 1 || to > n || from > to || at < 1 || at > n + 1) return entryError();
                if (cmd == U'M' && at > from && at <= to + 1) return entryError();
                std::vector<std::u32string> block;
                for (int k = from; k <= to; ++k) block.push_back(lineText(k));
                if (cmd == U'C') {
                    std::vector<std::u32string> all;
                    for (int r = 0; r < std::max(1, times); ++r) all.insert(all.end(), block.begin(), block.end());
                    insertLines(at, all);
                    cur = at;
                } else {
                    if (at > to) {
                        insertLines(at, block);
                        deleteLines(from, to);
                        cur = at - (int)block.size();
                    } else {
                        deleteLines(from, to);
                        insertLines(at, block);
                        cur = at;
                    }
                }
                return;
            }
            case U'T': {
                std::u32string f = rest;
                while (!f.empty() && f[0] == U' ') f.erase(0, 1);
                if (f.empty()) return entryError();
                std::wstring path = A.fullPath(toW(f));
                Editor tmp(std::make_shared<Document>());
                std::wstring err;
                if (!A.openInto(tmp, path, err)) {
                    out(U("File not found"));
                    return;
                }
                std::vector<std::u32string> ls;
                for (const Para& p : tmp.doc->paras) {
                    std::u32string s;
                    for (const Ch& ch : p.t) s += ch.c;
                    ls.push_back(s);
                }
                if (ls.size() == 1 && ls[0].empty()) ls.clear();
                insertLines(std::clamp(ga ? a : cur, 1, n + 1), ls);
                return;
            }
            case U'A':
            case U'W': return;  // the whole file is in memory: nothing to append or write
            case U'E': {
                Editor& e = Ed();
                if (e.doc->path.empty()) {
                    out(U("No file name: use \"EDLIN filename\" to name a new file"));
                    return;
                }
                std::wstring err;
                if (!A.save(e, e.doc->path, err)) {
                    out(fromW(err));
                    return;
                }
                toDos();
                return;
            }
            case U'Q':
                ask1(U("Abort edit (Y/N)? "), [this](bool y) {
                    if (!y) return;
                    Editor& e = Ed();
                    std::wstring err;
                    if (!e.doc->path.empty() && fileExists(e.doc->path)) A.reload(e, ENC_AUTO, err);
                    else e.doc->dirty = false;
                    toDos();
                });
                return;
            case U'?':
                for (int k = 0; kEdlinHelp[k]; ++k) out(U(kEdlinHelp[k]));
                return;
            default: entryError(); return;
        }
    }
    void walkNext(bool query, bool afterNo) {
        for (; walk.line <= walk.last; ++walk.line) {
            std::u32string l = lineText(walk.line);
            size_t k = l.find(walk.from);
            if (k == std::u32string::npos) continue;
            int at = walk.line;
            if (!walk.replace) {
                listLine(at, false);
                cur = at;
                ++walk.line;
                if (query)
                    ask1(U("O.K.? "), [this, query](bool y) {
                        if (!y) walkNext(query, true);
                    });
                return;
            }
            // replace every occurrence on the line
            std::u32string nl;
            size_t p = 0;
            while ((k = l.find(walk.from, p)) != std::u32string::npos) {
                nl += l.substr(p, k - p) + walk.to;
                p = k + walk.from.size();
            }
            nl += l.substr(p);
            ++walk.line;
            if (query) {
                std::u32string lab = itou(at);
                while (lab.size() < 8) lab = U" " + lab;
                out(lab + U": " + nl);
                ask1(U("O.K.? "), [this, at, nl, query](bool y) {
                    if (y) {
                        setLine(at, nl);
                        cur = at;
                    }
                    walkNext(query, true);
                });
                return;
            }
            setLine(at, nl);
            listLine(at, false);
            cur = at;
        }
        if (!walk.replace && !afterNo) out(U("Not found"));
        else if (!walk.replace && afterNo) out(U("Not found"));
    }
    void toDos() {
        out(U(""));
        mode = M_DOS;
    }
    void dosCommand(const std::u32string& line0) {
        std::u32string line = line0;
        while (!line.empty() && line[0] == U' ') line.erase(0, 1);
        while (!line.empty() && line.back() == U' ') line.pop_back();
        if (line.empty()) return;
        std::u32string word = line, arg;
        size_t sp = line.find(U' ');
        if (sp != std::u32string::npos) {
            word = line.substr(0, sp);
            arg = line.substr(sp + 1);
            while (!arg.empty() && arg[0] == U' ') arg.erase(0, 1);
        }
        word = upper(word);
        if (word == U"EDLIN") {
            if (arg.empty()) {
                out(U("File name must be specified"));
                return;
            }
            std::wstring path = A.fullPath(toW(arg));
            bool existed = fileExists(path);
            std::wstring err;
            if (!A.open(path, 0, err)) {
                out(fromW(err));
                return;
            }
            out(existed ? U("End of input file") : U("New file"));
            cur = 1;
            firstPage = true;
            mode = M_CMD;
        } else if (word == U"DIR") {
            std::vector<DirEntry> v = listDir(A.cwd(), arg.empty() ? L"*.*" : toW(arg));
            out(U(""));
            out(U(" Directory of ") + fromW(A.cwd()));
            out(U(""));
            int files = 0;
            for (const DirEntry& d : v) {
                if (d.name == L"." || d.name == L"..") continue;
                std::u32string n = fromW(d.name);
                std::u32string row = n;
                while (row.size() < 28) row += U' ';
                std::u32string sz = d.dir ? U"<DIR>" : itou((long long)d.size);
                while (sz.size() < 12) sz = U" " + sz;
                out(row + sz + U"  " + fmtFileTime(d.mtime, false));
                if (!d.dir) ++files;
            }
            out(U("        ") + itou(files) + U(" file(s)"));
        } else if (word == U"CLS") {
            log.clear();
        } else if (word == U"CD" || word == U"CHDIR") {
            if (arg.empty()) out(fromW(A.cwd()));
            else if (isDir(A.fullPath(toW(arg)))) A.setCwd(A.fullPath(toW(arg)));
            else out(U("Invalid directory"));
        } else if (word == U"EXIT") {
            exitCheck();
        } else {
            out(U("Bad command or file name"));
        }
    }
};

}  // namespace

Theme* makeEdlinTheme(App& a) { return new EdlinTheme(a); }
