// archive.cpp - two DOS file utilities for archives and backups, on real files:
//   SHEZ (Jim Derr, 1988-), the archive shell that sat in front of PKZIP: the files of a folder
//     with the archives shown apart, Enter opens a .ZIP and lists what is in it (size, packed,
//     ratio, date), Space tags, E extracts, V views a member, A adds files to an archive, D
//     deletes members, T tests every member's CRC.
//   Fastback Plus (Fifth Generation Systems, 1989), the backup program: Backup copies a folder
//     (and its subfolders) into a backup set - here a .ZIP in %APPDATA%\RetroWrite\Fastback -
//     with the progress screen counting files and bytes; Restore puts a set's files back (all or
//     the tagged ones, to where they came from or another folder); Compare checks a set against
//     the disk.
// Both are built from memory of the programs; the archives are ordinary .ZIP files (miniz).
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <set>
#include "look.h"
#include "third_party/miniz.h"
#include "vgafont.h"

using namespace look;

std::wstring rwDataDir(const wchar_t* sub);  // shell/external.cpp

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::u32string upW(const std::wstring& w) {
    std::u32string u = fromW(w);
    for (auto& c : u) c = upc(c);
    return u;
}
std::u32string num(unsigned long long v) {
    std::string s = std::to_string(v), o;
    int k = 0;
    for (int i = (int)s.size() - 1; i >= 0; --i) {
        o.insert(o.begin(), s[i]);
        if (++k % 3 == 0 && i > 0) o.insert(o.begin(), ',');
    }
    return U8(o);
}
std::u32string padR(std::u32string s, int w) {
    if ((int)s.size() > w) s.resize(std::max(0, w));
    while ((int)s.size() < w) s += U' ';
    return s;
}
std::u32string padL(std::u32string s, int w) {
    while ((int)s.size() < w) s = U" " + s;
    return s;
}
std::u32string dosDate(time_t t) {
    struct tm lt;
    localtime_s(&lt, &t);
    char b[32];
    std::snprintf(b, sizeof b, "%02d-%02d-%02d %02d:%02d", lt.tm_mon + 1, lt.tm_mday, lt.tm_year % 100, lt.tm_hour, lt.tm_min);
    return U8(b);
}
std::u32string dosDateFt(unsigned long long ft) {
    if (!ft) return U"";
    unsigned long long secs = ft / 10000000ULL;
    if (secs < 11644473600ULL) return U"";
    return dosDate((time_t)(secs - 11644473600ULL));
}
bool isZip(const std::wstring& name) {
    std::wstring e = lowerW(extOf(name));
    return e == L".zip";
}

// a .ZIP read into memory
struct Zip {
    struct Item {
        std::string name;  // UTF-8, with / separators
        unsigned long long size = 0, packed = 0;
        time_t time = 0;
        bool dir = false;
        int index = 0;
    };
    std::string data;
    std::vector<Item> items;
    bool load(const std::wstring& path, std::wstring& err) {
        items.clear();
        if (!readFileBytes(path, data)) {
            err = L"Can't read the archive";
            return false;
        }
        mz_zip_archive z{};
        if (!mz_zip_reader_init_mem(&z, data.data(), data.size(), 0)) {
            err = L"Not a ZIP archive";
            return false;
        }
        int n = (int)mz_zip_reader_get_num_files(&z);
        for (int i = 0; i < n; ++i) {
            mz_zip_archive_file_stat st;
            if (!mz_zip_reader_file_stat(&z, i, &st)) continue;
            Item it;
            it.name = st.m_filename;
            it.size = st.m_uncomp_size;
            it.packed = st.m_comp_size;
            it.time = st.m_time;
            it.dir = st.m_is_directory != 0;
            it.index = i;
            items.push_back(it);
        }
        mz_zip_reader_end(&z);
        return true;
    }
    bool extract(int index, std::string& out) {
        mz_zip_archive z{};
        if (!mz_zip_reader_init_mem(&z, data.data(), data.size(), 0)) return false;
        size_t sz = 0;
        void* p = mz_zip_reader_extract_to_heap(&z, index, &sz, 0);
        bool ok = p != nullptr;
        if (ok) out.assign((const char*)p, sz);
        if (p) mz_free(p);
        mz_zip_reader_end(&z);
        return ok;
    }
};

// write a .ZIP from (name, bytes) pairs, keeping members of an old archive that aren't replaced
bool writeZip(const std::wstring& path, const std::vector<std::pair<std::string, std::string>>& add, Zip* keep,
              const std::set<int>& drop, bool compress, std::wstring& err) {
    mz_zip_archive w{};
    if (!mz_zip_writer_init_heap(&w, 0, 65536)) {
        err = L"Out of memory";
        return false;
    }
    std::set<std::string> added;
    for (auto& a : add) added.insert(a.first);
    if (keep) {
        mz_zip_archive r{};
        if (mz_zip_reader_init_mem(&r, keep->data.data(), keep->data.size(), 0)) {
            for (auto& it : keep->items)
                if (!drop.count(it.index) && !added.count(it.name)) mz_zip_writer_add_from_zip_reader(&w, &r, it.index);
            mz_zip_reader_end(&r);
        }
    }
    for (auto& a : add)
        if (!mz_zip_writer_add_mem(&w, a.first.c_str(), a.second.data(), a.second.size(), compress ? MZ_DEFAULT_COMPRESSION : MZ_NO_COMPRESSION)) {
            mz_zip_writer_end(&w);
            err = L"Can't add " + utf8ToW(a.first);
            return false;
        }
    void* buf = nullptr;
    size_t sz = 0;
    bool ok = mz_zip_writer_finalize_heap_archive(&w, &buf, &sz) != 0;
    if (ok) ok = writeFileBytes(path, std::string((const char*)buf, sz));
    mz_zip_writer_end(&w);
    if (!ok) err = L"Can't write " + path;
    return ok;
}

// make the folders of a path
void makeDirs(const std::wstring& dir) {
    if (dir.size() < 3) return;
    std::wstring p;
    for (size_t i = 0; i < dir.size(); ++i) {
        p += dir[i];
        if ((dir[i] == L'\\' || i + 1 == dir.size()) && p.size() > 3) CreateDirectoryW(p.c_str(), nullptr);
    }
}
std::wstring zipToWin(const std::string& name) {
    std::wstring w = utf8ToW(name);
    for (auto& c : w)
        if (c == L'/') c = L'\\';
    return w;
}
// a member name must stay inside the folder it is extracted to
bool safeName(const std::string& n) {
    if (n.empty() || n[0] == '/' || n[0] == '\\' || n.find(':') != std::string::npos) return false;
    return n.find("..") == std::string::npos;
}

// ==================================================================== a text viewer box
struct Viewer {
    bool on = false;
    std::u32string title;
    std::vector<std::u32string> lines;
    int top = 0;
    void open(const std::u32string& t, const std::string& bytes) {
        on = true;
        title = t;
        lines.clear();
        top = 0;
        std::u32string cur;
        size_t n = std::min<size_t>(bytes.size(), 512 * 1024);
        for (size_t i = 0; i < n; ++i) {
            unsigned char c = (unsigned char)bytes[i];
            if (c == '\n') {
                lines.push_back(cur);
                cur.clear();
            } else if (c == '\r') {
            } else if (c == '\t') cur += U"    ";
            else cur += c < 32 ? U'.' : cp437_to_uni[c];
        }
        if (!cur.empty()) lines.push_back(cur);
    }
    void draw(Screen& s, int W, int H, uint8_t frame, uint8_t text) {
        int x = 2, y = 2, w = W - 4, h = H - 4;
        s.fill(x, y, w, h, U' ', text);
        s.box(x, y, w, h, frame, true);
        s.text(x + 2, y, U" " + title + U" ", frame, w - 4);
        for (int i = 0; i < h - 2; ++i)
            if (top + i < (int)lines.size()) s.text(x + 1, y + 1 + i, lines[top + i], text, w - 2);
        std::u32string f = U" Lines " + itou(top + 1) + U"-" + itou(std::min((int)lines.size(), top + h - 2)) + U" of " +
                           itou((int)lines.size()) + U"   Esc closes ";
        s.text(x + w - (int)f.size() - 2, y + h - 1, f, frame);
    }
    bool key(const Key& k, int H) {
        int page = std::max(1, H - 7);
        switch (k.vk) {
            case VK_ESCAPE: case VK_RETURN: on = false; return true;
            case VK_UP: top = std::max(0, top - 1); return true;
            case VK_DOWN: top = std::min(std::max(0, (int)lines.size() - 1), top + 1); return true;
            case VK_PRIOR: top = std::max(0, top - page); return true;
            case VK_NEXT: top = std::min(std::max(0, (int)lines.size() - 1), top + page); return true;
            case VK_HOME: top = 0; return true;
            case VK_END: top = std::max(0, (int)lines.size() - page); return true;
        }
        return true;
    }
};

// ==================================================================== SHEZ
class ShezTheme : public LookBase {
public:
    explicit ShezTheme(App& a) : LookBase(a) {
        dir = A.cwd();
        loadDir();
    }
    const wchar_t* name() const override { return L"SHEZ"; }
    bool idle() const override { return pr.type == Prompt::NONE && !view.on; }

    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.clear(cBack);
        s.curOn = false;
        // the title and the path
        s.fill(0, 0, W, 1, U' ', cBar);
        s.text(1, 0, U"SHEZ - the archive shell (a RetroWrite look)", cBar, W - 22);
        std::u32string t = dosDate(time(nullptr));
        s.text(W - (int)t.size() - 1, 0, t, cBar);
        std::u32string where = inZip ? upW(zipPath) : upW(dir);
        s.text(1, 1, where, cHead, W - 2);
        int y0 = 3, rows = H - y0 - 3;
        listRows = rows;
        if (inZip) {
            s.text(1, 2, padR(U"Name", 34) + padL(U"Size", 10) + padL(U"Packed", 11) + padL(U"Ratio", 6) + U"  Date     Time", cHead, W - 2);
            ensureVisible(sel, (int)zip.items.size(), rows);
            for (int i = 0; i < rows && top + i < (int)zip.items.size(); ++i) {
                const Zip::Item& it = zip.items[top + i];
                bool on = top + i == sel, tag = tagged.count(top + i) > 0;
                uint8_t a = on ? cSel : tag ? cTag : cText;
                int ratio = it.size ? (int)(100 - (it.packed * 100 / std::max<unsigned long long>(1, it.size))) : 0;
                std::u32string line = padR(U8(it.name), 34) + padL(num(it.size), 10) + padL(num(it.packed), 11) + padL(itou(ratio) + U"%", 6) +
                                      U"  " + dosDate(it.time);
                s.fill(0, y0 + i, W, 1, U' ', a);
                s.put(0, y0 + i, tag ? U'\x25ba' : U' ', a);
                s.text(1, y0 + i, line, a, W - 2);
            }
            unsigned long long tot = 0, pk = 0;
            for (auto& it : zip.items) {
                tot += it.size;
                pk += it.packed;
            }
            s.text(1, H - 3, itou((int)zip.items.size()) + U" files   " + num(tot) + U" bytes   packed " + num(pk) +
                                 (tagged.empty() ? U"" : U"   tagged " + itou((int)tagged.size())),
                   cHead, W - 2);
        } else {
            s.text(1, 2, padR(U"Name", 26) + padL(U"Size", 10) + U"  Date     Time", cHead, W - 2);
            ensureVisible(sel, (int)entries.size(), rows);
            for (int i = 0; i < rows && top + i < (int)entries.size(); ++i) {
                const DirEntry& e = entries[top + i];
                bool on = top + i == sel, tag = tagged.count(top + i) > 0;
                uint8_t a = on ? cSel : tag ? cTag : e.dir ? cDir : isZip(e.name) ? cArc : cText;
                std::u32string line = padR(upW(e.name), 26) + (e.dir ? padL(U"<DIR>", 10) : padL(num(e.size), 10)) + U"  " + dosDateFt(e.mtime);
                s.fill(0, y0 + i, W, 1, U' ', a);
                s.put(0, y0 + i, tag ? U'\x25ba' : U' ', a);
                s.text(1, y0 + i, line, a, W - 2);
            }
            s.text(1, H - 3, itou((int)entries.size()) + U" entries" + (tagged.empty() ? U"" : U"   tagged " + itou((int)tagged.size())),
                   cHead, W - 2);
        }
        // the keys
        s.fill(0, H - 2, W, 2, U' ', cBar);
        std::u32string k1 = inZip ? U" Enter/V View  E Extract  T Test  D Delete  Space Tag  Esc Back to the files"
                                  : U" Enter Open  V View  A Add to archive  E Extract all  Space Tag  Q Quit";
        s.text(0, H - 2, k1, cBar, W);
        if (!msg.empty()) s.text(1, H - 1, fitMsg(msg, W - 2), cMsg, W - 2);
        if (pr.type != Prompt::NONE) {
            s.fill(0, H - 1, W, 1, U' ', cBar);
            drawPrompt(s, 1, H - 1, cBar, cMsg);
        }
        if (view.on) view.draw(s, W, H, cHead, cText);
    }

    void onKey(const Key& k) override {
        eatChar = false;
        if (promptKey(k)) return;
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (view.on) {
            view.key(k, H);
            eatChar = true;
            return;
        }
        msg.clear();
        int n = inZip ? (int)zip.items.size() : (int)entries.size();
        switch (k.vk) {
            case VK_UP: sel = std::max(0, sel - 1); return;
            case VK_DOWN: sel = std::min(std::max(0, n - 1), sel + 1); return;
            case VK_PRIOR: sel = std::max(0, sel - std::max(1, listRows - 1)); return;
            case VK_NEXT: sel = std::min(std::max(0, n - 1), sel + std::max(1, listRows - 1)); return;
            case VK_HOME: sel = 0; return;
            case VK_END: sel = std::max(0, n - 1); return;
            case VK_RETURN: eatChar = true; enter(); return;
            case VK_ESCAPE:
            case VK_BACK:
                eatChar = true;
                if (inZip) closeZip();
                else upDir();
                return;
            case VK_SPACE:
                eatChar = true;
                if (n) {
                    if (tagged.count(sel)) tagged.erase(sel);
                    else if (inZip || !entries[sel].dir) tagged.insert(sel);
                    sel = std::min(n - 1, sel + 1);
                }
                return;
            default: break;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (view.on) return;
        c = upc(c);
        if (inZip) {
            switch (c) {
                case U'V': viewMember(); return;
                case U'E': extractMembers(false); return;
                case U'T': testZip(); return;
                case U'D': deleteMembers(); return;
                case U'Q': closeZip(); return;
            }
            return;
        }
        switch (c) {
            case U'V': viewFile(); return;
            case U'A': addFiles(); return;
            case U'E':
                if (!entries.empty() && isZip(entries[sel].name)) {
                    if (openZip(dir + L"\\" + entries[sel].name)) extractMembers(true);
                } else msg = U"Put the bar on a .ZIP to extract it";
                return;
            case U'Q': exitCheck(); return;
            case U'R': loadDir(); return;
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (view.on || pr.type != Prompt::NONE) return;
        int i = top + (y - 3);
        int n = inZip ? (int)zip.items.size() : (int)entries.size();
        if (y >= 3 && y < 3 + listRows && i < n) {
            if (ev == ME_DOWN) sel = i;
            if (ev == ME_DBL) {
                sel = i;
                enter();
            }
        }
    }
    void onWheel(int lines) override {
        int n = inZip ? (int)zip.items.size() : (int)entries.size();
        sel = std::clamp(sel - lines * 3, 0, std::max(0, n - 1));
    }

private:
    std::wstring dir, zipPath;
    std::vector<DirEntry> entries;
    Zip zip;
    bool inZip = false;
    int sel = 0, top = 0, listRows = 20;
    std::set<int> tagged;
    Viewer view;
    const uint8_t cBack = AT(LIGHTGRAY, BLUE), cText = AT(WHITE, BLUE), cDir = AT(YELLOW, BLUE), cArc = AT(LIGHTGREEN, BLUE),
                  cSel = AT(BLACK, CYAN), cTag = AT(LIGHTCYAN, BLUE), cHead = AT(LIGHTCYAN, BLUE), cBar = AT(BLACK, LIGHTGRAY),
                  cMsg = AT(RED, LIGHTGRAY);

    void ensureVisible(int s, int n, int rows) {
        if (s < top) top = s;
        if (s >= top + rows) top = s - rows + 1;
        top = std::clamp(top, 0, std::max(0, n - rows));
    }
    void loadDir() {
        entries.clear();
        tagged.clear();
        std::vector<DirEntry> all = listDir(dir, L"*");
        std::vector<DirEntry> dirs, arcs, files;
        if (dir.size() > 3) {
            DirEntry up;
            up.name = L"..";
            up.dir = true;
            dirs.push_back(up);
        }
        for (auto& e : all) {
            if (e.name == L"." || e.name == L"..") continue;
            (e.dir ? dirs : isZip(e.name) ? arcs : files).push_back(e);
        }
        auto byName = [](const DirEntry& a, const DirEntry& b) { return lowerW(a.name) < lowerW(b.name); };
        std::sort(dirs.begin() + (dir.size() > 3 ? 1 : 0), dirs.end(), byName);
        std::sort(arcs.begin(), arcs.end(), byName);
        std::sort(files.begin(), files.end(), byName);
        entries = dirs;
        entries.insert(entries.end(), arcs.begin(), arcs.end());
        entries.insert(entries.end(), files.begin(), files.end());
        sel = std::min(sel, std::max(0, (int)entries.size() - 1));
    }
    void upDir() {
        if (dir.size() <= 3) return;
        size_t p = dir.find_last_of(L'\\');
        std::wstring from = dir.substr(p + 1);
        dir = p <= 2 ? dir.substr(0, 3) : dir.substr(0, p);
        sel = 0;
        loadDir();
        for (int i = 0; i < (int)entries.size(); ++i)
            if (lowerW(entries[i].name) == lowerW(from)) sel = i;
    }
    void enter() {
        if (inZip) {
            viewMember();
            return;
        }
        if (entries.empty()) return;
        const DirEntry& e = entries[sel];
        if (e.dir) {
            if (e.name == L"..") {
                upDir();
                return;
            }
            dir = dir.back() == L'\\' ? dir + e.name : dir + L"\\" + e.name;
            sel = top = 0;
            loadDir();
            return;
        }
        if (isZip(e.name)) {
            openZip(dir + L"\\" + e.name);
            return;
        }
        viewFile();
    }
    bool openZip(const std::wstring& p) {
        std::wstring err;
        if (!zip.load(p, err)) {
            error(err);
            return false;
        }
        zipPath = p;
        inZip = true;
        tagged.clear();
        sel = top = 0;
        return true;
    }
    void closeZip() {
        inZip = false;
        tagged.clear();
        loadDir();
        for (int i = 0; i < (int)entries.size(); ++i)
            if (lowerW(dir + L"\\" + entries[i].name) == lowerW(zipPath)) sel = i;
    }
    std::vector<int> chosen() const {
        std::vector<int> v(tagged.begin(), tagged.end());
        if (v.empty()) v.push_back(sel);
        return v;
    }
    void viewFile() {
        if (entries.empty() || entries[sel].dir) return;
        std::string bytes;
        if (!readFileBytes(dir + L"\\" + entries[sel].name, bytes)) {
            error("Can't read the file");
            return;
        }
        view.open(upW(entries[sel].name), bytes);
    }
    void viewMember() {
        if (zip.items.empty()) return;
        const Zip::Item& it = zip.items[sel];
        if (it.dir) return;
        std::string bytes;
        if (!zip.extract(it.index, bytes)) {
            error("CRC error or damaged member");
            return;
        }
        view.open(U8(it.name), bytes);
    }
    void extractMembers(bool all) {
        std::wstring base = dirOf(zipPath);
        std::u32string def = fromW(base);
        std::vector<int> which;
        if (all) for (int i = 0; i < (int)zip.items.size(); ++i) which.push_back(i);
        else which = chosen();
        ask(U"Extract " + itou((int)which.size()) + U" file(s) to: ", def, [this, which, all](const std::u32string& v) {
            if (v.empty()) return;
            std::wstring to = A.fullPath(toW(v));
            makeDirs(to);
            int ok = 0, bad = 0, skipped = 0;
            for (int i : which) {
                const Zip::Item& it = zip.items[i];
                if (it.dir) continue;
                if (!safeName(it.name)) {
                    ++skipped;
                    continue;
                }
                std::string bytes;
                std::wstring dest = to + L"\\" + zipToWin(it.name);
                makeDirs(dirOf(dest));
                if (zip.extract(it.index, bytes) && writeFileBytes(dest, bytes)) ++ok;
                else ++bad;
            }
            msg = U"Extracted " + itou(ok) + U" file(s)" + (bad ? U", " + itou(bad) + U" failed" : U"") +
                  (skipped ? U", " + itou(skipped) + U" skipped (unsafe names)" : U"");
            tagged.clear();
            if (all) closeZip();
        });
    }
    void testZip() {
        int ok = 0, bad = 0;
        for (auto& it : zip.items) {
            if (it.dir) continue;
            std::string b;
            if (zip.extract(it.index, b)) ++ok;
            else ++bad;
        }
        msg = bad ? U"Testing: " + itou(bad) + U" member(s) FAILED, " + itou(ok) + U" OK" : U"Testing: all " + itou(ok) + U" members OK";
    }
    void deleteMembers() {
        std::vector<int> which = chosen();
        askYN(U"Delete " + itou((int)which.size()) + U" member(s) from " + upW(fileNameOf(zipPath)) + U"? (Y/N) ", [this, which](bool y) {
            if (!y) return;
            std::set<int> drop;
            for (int i : which) drop.insert(zip.items[i].index);
            std::wstring err;
            if (!writeZip(zipPath, {}, &zip, drop, true, err)) {
                error(err);
                return;
            }
            openZip(zipPath);
            msg = U"Deleted " + itou((int)which.size()) + U" member(s)";
        });
    }
    void addFiles() {
        std::vector<int> which;
        for (int i : chosen())
            if (i < (int)entries.size() && !entries[i].dir) which.push_back(i);
        if (which.empty()) {
            msg = U"Tag files with Space (or put the bar on one) first";
            return;
        }
        ask(U"Add " + itou((int)which.size()) + U" file(s) to archive: ", U"NEW.ZIP", [this, which](const std::u32string& v) {
            if (v.empty()) return;
            std::wstring p = toW(v);
            if (p.find_first_of(L"\\/:") == std::wstring::npos) p = dir + L"\\" + p;
            if (extOf(p).empty()) p += L".ZIP";
            Zip old;
            std::wstring err;
            bool hadOld = fileExists(p) && old.load(p, err);
            std::vector<std::pair<std::string, std::string>> add;
            for (int i : which) {
                std::string b;
                if (readFileBytes(dir + L"\\" + entries[i].name, b)) add.push_back({wToUtf8(entries[i].name), b});
            }
            if (!writeZip(p, add, hadOld ? &old : nullptr, {}, true, err)) {
                error(err);
                return;
            }
            msg = U"Added " + itou((int)add.size()) + U" file(s) to " + upW(fileNameOf(p));
            loadDir();
        });
    }
};

// ==================================================================== Fastback Plus
class FastbackTheme : public LookBase {
public:
    explicit FastbackTheme(App& a) : LookBase(a) { setDir = rwDataDir(L"Fastback"); }
    const wchar_t* name() const override { return L"Fastback Plus"; }
    bool idle() const override { return pr.type == Prompt::NONE && screen == SC_MENU && !view.on; }

    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        takeNotice();
        s.clear(cBack);
        s.curOn = false;
        // the title bar and the menu line
        s.fill(0, 0, W, 1, U' ', cTitle);
        s.text(2, 0, U"FASTBACK PLUS  (a RetroWrite look)", cTitle);
        std::u32string t = dosDate(time(nullptr));
        s.text(W - (int)t.size() - 2, 0, t, cTitle);
        s.fill(0, 1, W, 1, U' ', cMenu);
        static const char* items[] = {"Backup", "Restore", "Compare", "Tools", "Options", "Quit"};
        int x = 2;
        menuX.clear();
        for (int i = 0; i < 6; ++i) {
            menuX.push_back(x);
            bool on = screen == SC_MENU && i == menuSel;
            std::u32string l = U8(items[i]);
            s.fill(x - 1, 1, (int)l.size() + 2, 1, U' ', on ? cMenuSel : cMenu);
            s.put(x, 1, l[0], on ? cMenuSel : cMenuHot);
            s.text(x + 1, 1, l.substr(1), on ? cMenuSel : cMenu);
            x += (int)l.size() + 4;
        }
        switch (screen) {
            case SC_MENU: drawMenuHelp(s); break;
            case SC_RUN: drawProgress(s); break;
            case SC_SETS: drawSets(s); break;
            case SC_FILES: drawFiles(s); break;
            case SC_REPORT: drawReport(s); break;
        }
        s.fill(0, H - 1, W, 1, U' ', cMenu);
        if (pr.type != Prompt::NONE) drawPrompt(s, 1, H - 1, cMenu, cMenuHot);
        else s.text(1, H - 1, msg.empty() ? hint() : msg, msg.empty() ? cMenu : cMenuHot, W - 2);
        if (view.on) view.draw(s, W, H, cTitle, cText);
    }

    void onKey(const Key& k) override {
        eatChar = false;
        if (promptKey(k)) return;
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU) return;
        if (view.on) {
            view.key(k, H);
            eatChar = true;
            return;
        }
        msg.clear();
        switch (screen) {
            case SC_MENU:
                switch (k.vk) {
                    case VK_LEFT: menuSel = (menuSel + 5) % 6; return;
                    case VK_RIGHT: menuSel = (menuSel + 1) % 6; return;
                    case VK_RETURN: eatChar = true; choose(menuSel); return;
                }
                return;
            case SC_RUN:
                if (k.vk == VK_ESCAPE) {
                    eatChar = true;
                    job.cancel = true;
                }
                return;
            case SC_REPORT:
                if (k.vk == VK_ESCAPE || k.vk == VK_RETURN) {
                    eatChar = true;
                    screen = SC_MENU;
                } else if (k.vk == VK_UP) repTop = std::max(0, repTop - 1);
                else if (k.vk == VK_DOWN) repTop = std::min(std::max(0, (int)report.size() - 1), repTop + 1);
                else if (k.vk == VK_NEXT) repTop = std::min(std::max(0, (int)report.size() - 1), repTop + H - 8);
                else if (k.vk == VK_PRIOR) repTop = std::max(0, repTop - (H - 8));
                return;
            case SC_SETS:
            case SC_FILES: {
                int n = screen == SC_SETS ? (int)sets.size() : (int)zip.items.size();
                switch (k.vk) {
                    case VK_UP: sel = std::max(0, sel - 1); return;
                    case VK_DOWN: sel = std::min(std::max(0, n - 1), sel + 1); return;
                    case VK_PRIOR: sel = std::max(0, sel - (H - 9)); return;
                    case VK_NEXT: sel = std::min(std::max(0, n - 1), sel + (H - 9)); return;
                    case VK_ESCAPE:
                        eatChar = true;
                        screen = screen == SC_FILES ? SC_SETS : SC_MENU;
                        sel = 0;
                        return;
                    case VK_SPACE:
                        eatChar = true;
                        if (screen == SC_FILES && n) {
                            if (tagged.count(sel)) tagged.erase(sel);
                            else tagged.insert(sel);
                            sel = std::min(n - 1, sel + 1);
                        }
                        return;
                    case VK_RETURN: eatChar = true; pickSet(); return;
                }
                return;
            }
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (view.on) return;
        c = upc(c);
        if (screen == SC_MENU) {
            static const char32_t hot[] = {U'B', U'R', U'C', U'T', U'O', U'Q'};
            for (int i = 0; i < 6; ++i)
                if (c == hot[i]) {
                    menuSel = i;
                    choose(i);
                }
            return;
        }
        if (screen == SC_FILES && c == U'A') {  // all
            for (int i = 0; i < (int)zip.items.size(); ++i) tagged.insert(i);
        }
        if (screen == SC_FILES && c == U'V' && !zip.items.empty()) {
            std::string b;
            if (zip.extract(zip.items[sel].index, b)) view.open(U8(zip.items[sel].name), b);
        }
    }
    void onMouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN || view.on || pr.type != Prompt::NONE) return;
        if (y == 1 && screen == SC_MENU)
            for (int i = 0; i < (int)menuX.size(); ++i)
                if (x >= menuX[i] - 1 && x < menuX[i] + 8) {
                    menuSel = i;
                    choose(i);
                }
    }

private:
    enum Screen_ { SC_MENU, SC_RUN, SC_SETS, SC_FILES, SC_REPORT };
    int screen = SC_MENU, menuSel = 0, sel = 0, top = 0, repTop = 0;
    std::vector<int> menuX;
    std::wstring setDir;
    std::vector<DirEntry> sets;
    int purpose = 0;  // what the set list is for: 1 restore, 2 compare, 3 erase
    Zip zip;
    std::wstring zipPath, setRoot;  // the set, and the folder it was made from (its catalog)
    std::set<int> tagged;
    std::vector<std::u32string> report;
    std::u32string reportTitle;
    bool compress = true, subdirs = true;
    Viewer view;
    // a backup in progress (a few files each screen update)
    struct Job {
        bool on = false, cancel = false;
        std::wstring root, dest;
        std::vector<std::wstring> todo;  // paths relative to root
        size_t next = 0;
        unsigned long long bytes = 0, total = 0;
        std::vector<std::pair<std::string, std::string>> data;
        std::u32string current;
        ULONGLONG started = 0;
    } job;
    const uint8_t cBack = AT(LIGHTGRAY, BLUE), cText = AT(WHITE, BLUE), cTitle = AT(WHITE, RED), cMenu = AT(BLACK, LIGHTGRAY),
                  cMenuHot = AT(RED, LIGHTGRAY), cMenuSel = AT(WHITE, BLACK), cBox = AT(YELLOW, BLUE), cSel = AT(BLACK, CYAN),
                  cTag = AT(LIGHTCYAN, BLUE);

    std::u32string hint() const {
        switch (screen) {
            case SC_MENU: return U"\x2190\x2192 choose, Enter selects, or press the red letter";
            case SC_RUN: return U"Backing up ...  Esc cancels";
            case SC_SETS: return U"\x2191\x2193 choose a backup set, Enter selects, Esc returns";
            case SC_FILES: return U"Space tags  A tags all  V views  Enter restores the tagged files (or all)  Esc returns";
            default: return U"Enter or Esc returns to the menu";
        }
    }
    void drawMenuHelp(Screen& s) {
        int x = 6, y = 5, w = W - 12, h = 12;
        s.box(x, y, w, h, cBox, true);
        static const char* lines[] = {
            "Backup   copies a folder (and its subfolders) into a backup set",
            "Restore  puts the files of a backup set back on the disk",
            "Compare  checks a backup set against the files on the disk",
            "Tools    erases old backup sets, shows where they are kept",
            "Options  compression and subfolders",
            "Quit     leaves Fastback",
        };
        for (int i = 0; i < 6; ++i) {
            s.text(x + 3, y + 2 + i, U8(lines[i]).substr(0, 1), cBox);
            s.text(x + 4, y + 2 + i, U8(lines[i]).substr(1), cText, w - 6);
        }
        s.text(x + 3, y + h - 2, U"Backup sets: " + fromW(setDir), cBack, w - 6);
    }
    void drawProgress(Screen& s) {
        stepJob();
        int x = 6, y = 4, w = W - 12, h = 12;
        s.box(x, y, w, h, cBox, true);
        s.text(x + 2, y, U" Backup in progress ", cBox);
        s.text(x + 3, y + 2, U"From      " + fromW(job.root), cText, w - 6);
        s.text(x + 3, y + 3, U"To        " + fromW(fileNameOf(job.dest)), cText, w - 6);
        s.text(x + 3, y + 5, U"Files     " + itou((int)job.next) + U" of " + itou((int)job.todo.size()), cText, w - 6);
        s.text(x + 3, y + 6, U"Bytes     " + num(job.bytes) + U" of " + num(job.total), cText, w - 6);
        s.text(x + 3, y + 7, U"Current   " + job.current, cText, w - 6);
        int bw = w - 8;
        int done = job.total ? (int)(job.bytes * bw / std::max<unsigned long long>(1, job.total)) : (job.todo.empty() ? bw : (int)(job.next * bw / job.todo.size()));
        for (int i = 0; i < bw; ++i) s.put(x + 4 + i, y + 9, i < done ? U'\x2588' : U'\x2591', cBox);
        if (job.on) A.redraw();
    }
    void drawSets(Screen& s) {
        static const char* what[] = {"", "Restore", "Compare", "Erase"};
        int x = 4, y = 3, w = W - 8, h = H - 5;
        s.box(x, y, w, h, cBox, true);
        s.text(x + 2, y, U" " + U8(what[std::clamp(purpose, 0, 3)]) + U": choose a backup set ", cBox);
        if (sets.empty()) s.text(x + 3, y + 2, U"No backup sets yet. Backup makes one.", cText);
        int rows = h - 2;
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        for (int i = 0; i < rows && top + i < (int)sets.size(); ++i) {
            const DirEntry& e = sets[top + i];
            uint8_t a = top + i == sel ? cSel : cText;
            s.fill(x + 1, y + 1 + i, w - 2, 1, U' ', a);
            s.text(x + 2, y + 1 + i, padR(upW(e.name), 30) + padL(num(e.size), 14) + U"   " + dosDateFt(e.mtime), a, w - 4);
        }
    }
    void drawFiles(Screen& s) {
        int x = 2, y = 3, w = W - 4, h = H - 5;
        s.box(x, y, w, h, cBox, true);
        s.text(x + 2, y, U" " + upW(fileNameOf(zipPath)) + U" - " + itou((int)zip.items.size()) + U" files, tagged " +
                             itou((int)tagged.size()) + U" ",
               cBox, w - 4);
        int rows = h - 2;
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        for (int i = 0; i < rows && top + i < (int)zip.items.size(); ++i) {
            const Zip::Item& it = zip.items[top + i];
            bool on = top + i == sel, tg = tagged.count(top + i) > 0;
            uint8_t a = on ? cSel : tg ? cTag : cText;
            s.fill(x + 1, y + 1 + i, w - 2, 1, U' ', a);
            s.put(x + 1, y + 1 + i, tg ? U'\x25ba' : U' ', a);
            s.text(x + 2, y + 1 + i, padR(U8(it.name), w - 32) + padL(num(it.size), 12) + U"  " + dosDate(it.time), a, w - 4);
        }
    }
    void drawReport(Screen& s) {
        int x = 2, y = 3, w = W - 4, h = H - 5;
        s.box(x, y, w, h, cBox, true);
        s.text(x + 2, y, U" " + reportTitle + U" ", cBox, w - 4);
        for (int i = 0; i < h - 2 && repTop + i < (int)report.size(); ++i) s.text(x + 2, y + 1 + i, report[repTop + i], cText, w - 4);
    }

    void choose(int i) {
        switch (i) {
            case 0: startBackup(); break;
            case 1: listSets(1); break;
            case 2: listSets(2); break;
            case 3: listSets(3); break;
            case 4:
                askYN(U"Compress the backup sets? (Y/N) ", [this](bool y) {
                    compress = y;
                    askYN(U"Include subfolders when backing up? (Y/N) ", [this](bool y2) { subdirs = y2; });
                });
                break;
            case 5: exitCheck(); break;
        }
    }
    void listSets(int why) {
        purpose = why;
        sets.clear();
        for (auto& e : listDir(setDir, L"*.zip"))
            if (!e.dir) sets.push_back(e);
        std::sort(sets.begin(), sets.end(), [](const DirEntry& a, const DirEntry& b) { return a.mtime > b.mtime; });
        sel = top = 0;
        screen = SC_SETS;
    }
    // the folders and files under root (relative paths), up to a limit
    void collect(const std::wstring& root, const std::wstring& rel, std::vector<std::wstring>& out, unsigned long long& total) {
        if (out.size() >= 5000) return;
        std::wstring here = rel.empty() ? root : root + L"\\" + rel;
        for (auto& e : listDir(here, L"*")) {
            if (e.name == L"." || e.name == L"..") continue;
            std::wstring r = rel.empty() ? e.name : rel + L"\\" + e.name;
            if (e.dir) {
                if (subdirs) collect(root, r, out, total);
            } else if (e.size <= 64ull * 1024 * 1024) {
                out.push_back(r);
                total += e.size;
            }
            if (out.size() >= 5000 || total > 1024ull * 1024 * 1024) return;
        }
    }
    void startBackup() {
        ask(U"Back up the folder: ", fromW(A.cwd()), [this](const std::u32string& v) {
            if (v.empty()) return;
            std::wstring root = A.fullPath(toW(v));
            while (root.size() > 3 && root.back() == L'\\') root.pop_back();
            job = Job{};
            job.root = root;
            collect(root, L"", job.todo, job.total);
            if (job.todo.empty()) {
                msg = U"There are no files to back up there";
                return;
            }
            SYSTEMTIME st;
            GetLocalTime(&st);
            wchar_t nm[64];
            swprintf(nm, 64, L"FB%04d%02d%02d-%02d%02d%02d.ZIP", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
            job.dest = setDir + L"\\" + nm;
            job.on = true;
            job.started = GetTickCount64();
            screen = SC_RUN;
        });
    }
    void stepJob() {
        if (!job.on) return;
        ULONGLONG t0 = GetTickCount64();
        while (job.next < job.todo.size() && GetTickCount64() - t0 < 40 && !job.cancel) {
            const std::wstring& r = job.todo[job.next++];
            std::string b;
            job.current = fromW(r);
            if (readFileBytes(job.root + L"\\" + r, b)) {
                std::string name = wToUtf8(r);
                for (auto& c : name)
                    if (c == '\\') c = '/';
                job.bytes += b.size();
                job.data.push_back({name, std::move(b)});
            }
        }
        if (job.cancel) {
            job = Job{};
            screen = SC_MENU;
            msg = U"Backup cancelled";
            return;
        }
        if (job.next < job.todo.size()) return;
        // the catalog: where the files came from
        job.data.push_back({"FASTBACK.CAT", "ROOT=" + wToUtf8(job.root) + "\r\nFILES=" + std::to_string(job.todo.size()) + "\r\n"});
        std::wstring err;
        bool ok = writeZip(job.dest, job.data, nullptr, {}, compress, err);
        int files = (int)job.todo.size();
        unsigned long long bytes = job.bytes;
        double secs = (GetTickCount64() - job.started) / 1000.0;
        std::wstring dest = job.dest, root = job.root;
        job = Job{};
        if (!ok) {
            error(err);
            screen = SC_MENU;
            return;
        }
        reportTitle = U"Backup complete";
        report = {U"Backup set   " + fromW(fileNameOf(dest)), U"From         " + fromW(root), U"Files        " + itou(files),
                  U"Bytes        " + num(bytes), U"Time         " + U8(std::to_string((int)secs)) + U" seconds", U"",
                  U"Restore puts these files back; Compare checks them against the disk."};
        repTop = 0;
        screen = SC_REPORT;
    }
    std::wstring catRoot() {
        for (auto& it : zip.items)
            if (it.name == "FASTBACK.CAT") {
                std::string b;
                if (!zip.extract(it.index, b)) break;
                size_t p = b.find("ROOT=");
                if (p == std::string::npos) break;
                size_t e = b.find_first_of("\r\n", p);
                return utf8ToW(b.substr(p + 5, e == std::string::npos ? std::string::npos : e - p - 5));
            }
        return L"";
    }
    void pickSet() {
        if (screen == SC_FILES) {
            restoreTagged();
            return;
        }
        if (sets.empty()) return;
        std::wstring p = setDir + L"\\" + sets[sel].name;
        if (purpose == 3) {
            askYN(U"Erase the backup set " + upW(sets[sel].name) + U"? (Y/N) ", [this, p](bool y) {
                if (y && DeleteFileW(p.c_str())) msg = U"Erased";
                listSets(3);
            });
            return;
        }
        std::wstring err;
        if (!zip.load(p, err)) {
            error(err);
            return;
        }
        zipPath = p;
        setRoot = catRoot();
        // the catalog is not one of the user's files
        zip.items.erase(std::remove_if(zip.items.begin(), zip.items.end(), [](const Zip::Item& it) { return it.name == "FASTBACK.CAT"; }),
                        zip.items.end());
        if (purpose == 2) {
            compareSet();
            return;
        }
        tagged.clear();
        sel = top = 0;
        screen = SC_FILES;
    }
    void compareSet() {
        Zip full;
        std::wstring err;
        full.load(zipPath, err);
        zip.data = full.data;
        std::wstring root = setRoot;
        report.clear();
        int same = 0, diff = 0, missing = 0;
        for (auto& it : zip.items) {
            if (it.dir || !safeName(it.name)) continue;
            std::string a, b;
            zip.extract(it.index, a);
            if (!readFileBytes(root + L"\\" + zipToWin(it.name), b)) {
                ++missing;
                report.push_back(U"Missing    " + U8(it.name));
            } else if (a != b) {
                ++diff;
                report.push_back(U"Different  " + U8(it.name));
            } else ++same;
        }
        report.insert(report.begin(), {U"Compared with " + fromW(root), U"Same " + itou(same) + U"   Different " + itou(diff) +
                                                                            U"   Missing " + itou(missing),
                                       U""});
        reportTitle = U"Compare - " + upW(fileNameOf(zipPath));
        repTop = 0;
        screen = SC_REPORT;
    }
    void restoreTagged() {
        Zip full;
        std::wstring err;
        if (!full.load(zipPath, err)) {
            error(err);
            return;
        }
        zip.data = full.data;
        std::wstring root = setRoot;
        std::vector<int> which(tagged.begin(), tagged.end());
        if (which.empty())
            for (int i = 0; i < (int)zip.items.size(); ++i) which.push_back(i);
        ask(U"Restore " + itou((int)which.size()) + U" file(s) to: ", fromW(root), [this, which](const std::u32string& v) {
            if (v.empty()) return;
            std::wstring to = A.fullPath(toW(v));
            askYN(U"Replace files that are already there? (Y/N) ", [this, which, to](bool replace) {
                int ok = 0, kept = 0, bad = 0;
                for (int i : which) {
                    const Zip::Item& it = zip.items[i];
                    if (it.dir || !safeName(it.name)) continue;
                    std::wstring dest = to + L"\\" + zipToWin(it.name);
                    if (!replace && fileExists(dest)) {
                        ++kept;
                        continue;
                    }
                    std::string b;
                    makeDirs(dirOf(dest));
                    if (zip.extract(it.index, b) && writeFileBytes(dest, b)) ++ok;
                    else ++bad;
                }
                reportTitle = U"Restore complete";
                report = {U"Restored to  " + fromW(to), U"Files        " + itou(ok), U"Kept         " + itou(kept) + U" (already there)",
                          U"Failed       " + itou(bad)};
                repTop = 0;
                screen = SC_REPORT;
            });
        });
    }
};

}  // namespace

Theme* makeShezTheme(App& a) { return new ShezTheme(a); }
Theme* makeFastbackTheme(App& a) { return new FastbackTheme(a); }
