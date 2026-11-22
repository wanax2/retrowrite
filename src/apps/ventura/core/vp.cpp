// vp.cpp - Ventura's model: style sheets, paragraphs and runs, text / style / chapter files.
#include "vp.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include "util.h"

namespace vp {

const char* alignName(int a) {
    static const char* n[] = {"Left", "Center", "Right", "Justified"};
    return a >= 0 && a < 4 ? n[a] : "Left";
}

static std::string lowerA(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}
static std::string upperA(std::string s) {
    for (auto& c : s) c = (char)toupper((unsigned char)c);
    return s;
}
static std::string trimA(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// ------------------------------------------------------------------ style sheet
int StyleSheet::find(const std::string& n) const {
    std::string l = lowerA(trimA(n));
    for (size_t i = 0; i < tags.size(); ++i)
        if (lowerA(tags[i].name) == l) return (int)i;
    return -1;
}
const Tag& StyleSheet::tag(const std::string& n) const {
    static Tag def;
    int i = find(n);
    if (i >= 0) return tags[i];
    i = find("Body Text");
    if (i >= 0) return tags[i];
    return tags.empty() ? def : tags[0];
}
StyleSheet StyleSheet::defaults() {
    StyleSheet s;
    s.name = "DEFAULT";
    auto t = [&](const char* n, const char* face, double size, bool b, bool i, int al, double above, double below) {
        Tag g;
        g.name = n;
        g.face = face;
        g.size = size;
        g.bold = b;
        g.italic = i;
        g.align = al;
        g.above = above;
        g.below = below;
        s.tags.push_back(g);
        return &s.tags.back();
    };
    t("Body Text", "Dutch", 12, false, false, VA_JUSTIFY, 0, 6)->indent = 0;
    Tag* h = t("Headline", "Swiss", 30, true, false, VA_CENTER, 0, 12);
    h->ruleBelow = true;
    t("Subhead", "Swiss", 16, true, false, VA_LEFT, 12, 4);
    t("Byline", "Dutch", 11, false, true, VA_LEFT, 0, 10);
    Tag* q = t("Quote", "Dutch", 14, false, true, VA_CENTER, 8, 8);
    q->ruleAbove = q->ruleBelow = true;
    q->left = q->right = 12;
    Tag* b = t("Bullet", "Dutch", 12, false, false, VA_LEFT, 0, 4);
    b->bullet = true;
    b->left = 18;
    b->indent = -12;
    t("Caption", "Swiss", 9, false, true, VA_LEFT, 2, 2);
    t("Sidebar", "Swiss", 10, false, false, VA_LEFT, 0, 4);
    return s;
}

// ------------------------------------------------------------------ paragraphs
std::u32string Para::plain() const {
    std::u32string s;
    for (auto& r : runs) s += r.text;
    return s;
}
int Para::length() const {
    int n = 0;
    for (auto& r : runs) n += (int)r.text.size();
    return n;
}
Run Para::styleAt(int off) const {
    // a character typed at off continues the character before it (the first run at the start)
    Run st;
    int pos = 0;
    const Run* hit = runs.empty() ? nullptr : &runs[0];
    for (auto& r : runs) {
        int n = (int)r.text.size();
        if (off - 1 >= pos && off - 1 < pos + n) {
            hit = &r;
            break;
        }
        pos += n;
    }
    if (hit) st = *hit;
    st.text.clear();
    return st;
}
void Para::insert(int off, const std::u32string& s, const Run& style) {
    if (s.empty()) return;
    off = std::clamp(off, 0, length());
    int pos = 0;
    for (size_t i = 0; i < runs.size(); ++i) {
        Run& r = runs[i];
        int n = (int)r.text.size();
        if (off <= pos + n) {
            int k = off - pos;
            if (r.sameStyle(style)) {
                r.text.insert((size_t)k, s);
            } else {
                Run tail = r;
                tail.text = r.text.substr((size_t)k);
                r.text.resize((size_t)k);
                Run mid = style;
                mid.text = s;
                runs.insert(runs.begin() + (long)i + 1, mid);
                runs.insert(runs.begin() + (long)i + 2, tail);
            }
            normalize();
            return;
        }
        pos += n;
    }
    Run mid = style;
    mid.text = s;
    runs.push_back(mid);
    normalize();
}
void Para::insert(int off, const std::u32string& s) { insert(off, s, styleAt(off)); }
void Para::erase(int a, int b) {
    a = std::max(0, a);
    b = std::min(length(), b);
    if (a >= b) return;
    int pos = 0;
    for (auto& r : runs) {
        int n = (int)r.text.size();
        int s0 = std::max(a, pos), s1 = std::min(b, pos + n);
        if (s0 < s1) r.text.erase((size_t)(s0 - pos), (size_t)(s1 - s0));
        pos += n;
    }
    normalize();
}
void Para::setStyle(int a, int b, int what, bool on) {
    a = std::max(0, a);
    b = std::min(length(), b);
    if (a >= b) return;
    std::vector<Run> out;
    int pos = 0;
    for (auto& r : runs) {
        int n = (int)r.text.size();
        int s0 = std::clamp(a - pos, 0, n), s1 = std::clamp(b - pos, 0, n);
        if (s0 > 0) {
            Run x = r;
            x.text = r.text.substr(0, (size_t)s0);
            out.push_back(x);
        }
        if (s1 > s0) {
            Run x = r;
            x.text = r.text.substr((size_t)s0, (size_t)(s1 - s0));
            if (what == 0) x.bold = on;
            else if (what == 1) x.italic = on;
            else if (what == 2) x.underline = on;
            else x.bold = x.italic = x.underline = false;
            out.push_back(x);
        }
        if (s1 < n) {
            Run x = r;
            x.text = r.text.substr((size_t)s1);
            out.push_back(x);
        }
        pos += n;
    }
    runs = out;
    normalize();
}
Para Para::split(int off) {
    Para rest;
    rest.tag = tag;
    int n = length();
    off = std::clamp(off, 0, n);
    int pos = 0;
    std::vector<Run> keep;
    for (auto& r : runs) {
        int len = (int)r.text.size();
        if (pos + len <= off) keep.push_back(r);
        else if (pos >= off) rest.runs.push_back(r);
        else {
            Run a = r, b = r;
            a.text = r.text.substr(0, (size_t)(off - pos));
            b.text = r.text.substr((size_t)(off - pos));
            keep.push_back(a);
            rest.runs.push_back(b);
        }
        pos += len;
    }
    runs = keep;
    normalize();
    rest.normalize();
    return rest;
}
void Para::append(const Para& o) {
    for (auto& r : o.runs) runs.push_back(r);
    normalize();
}
void Para::normalize() {
    std::vector<Run> out;
    for (auto& r : runs) {
        if (r.text.empty()) continue;
        if (!out.empty() && out.back().sameStyle(r)) out.back().text += r.text;
        else out.push_back(r);
    }
    runs = out;
}

// ------------------------------------------------------------------ chapter
Article* Chapter::article(const std::string& n) {
    int i = articleIndex(n);
    return i < 0 ? nullptr : &articles[i];
}
int Chapter::articleIndex(const std::string& n) const {
    std::string l = lowerA(n);
    for (size_t i = 0; i < articles.size(); ++i)
        if (lowerA(articles[i].name) == l) return (int)i;
    return -1;
}
Article& Chapter::addArticle(const std::string& n, const std::string& p) {
    if (Article* a = article(n)) return *a;
    Article a;
    a.name = n;
    a.path = p;
    articles.push_back(a);
    return articles.back();
}

// ------------------------------------------------------------------ Ventura text files
std::vector<Para> parseText(const std::string& utf8) {
    std::u32string t = fromUtf8(utf8);
    // line ends to \n
    std::u32string s;
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] == U'\r') {
            s += U'\n';
            if (i + 1 < t.size() && t[i + 1] == U'\n') ++i;
        } else s += t[i];
    }
    // paragraphs: separated by blank lines; a line starting "@" also starts one
    std::vector<std::u32string> blocks;
    std::u32string cur;
    size_t i = 0;
    while (i <= s.size()) {
        size_t e = s.find(U'\n', i);
        if (e == std::u32string::npos) e = s.size();
        std::u32string line = s.substr(i, e - i);
        bool blank = line.find_first_not_of(U" \t") == std::u32string::npos;
        if (blank) {
            if (!cur.empty()) blocks.push_back(cur);
            cur.clear();
        } else if (line[0] == U'@' && line.find(U'=') != std::u32string::npos && !cur.empty()) {
            blocks.push_back(cur);
            cur = line;
        } else {
            if (!cur.empty()) cur += U' ';
            cur += line;
        }
        if (e >= s.size()) break;
        i = e + 1;
    }
    if (!cur.empty()) blocks.push_back(cur);
    std::vector<Para> out;
    for (auto& b : blocks) {
        Para p;
        size_t start = 0;
        if (b[0] == U'@') {
            size_t eq = b.find(U'=');
            if (eq != std::u32string::npos) {
                p.tag = trimA(toUtf8(b.substr(1, eq - 1)));
                // Ventura wrote tag names in capitals: keep what the style sheet calls them
                start = eq + 1;
                while (start < b.size() && b[start] == U' ') ++start;
            }
        }
        Run cur;
        for (size_t k = start; k < b.size(); ++k) {
            char32_t c = b[k];
            if (c == U'<') {
                if (k + 1 < b.size() && b[k + 1] == U'<') {
                    cur.text += U'<';
                    ++k;
                    continue;
                }
                size_t e = b.find(U'>', k);
                if (e != std::u32string::npos && e - k <= 6) {
                    std::string code = upperA(toUtf8(b.substr(k + 1, e - k - 1)));
                    Run next = cur;
                    next.text.clear();
                    bool known = true;
                    if (code == "B") next.bold = true;
                    else if (code == "I") next.italic = true;
                    else if (code == "BI" || code == "IB") next.bold = next.italic = true;
                    else if (code == "U") next.underline = true;
                    else if (code == "D" || code == "MD") next.bold = next.italic = next.underline = false;
                    else known = false;
                    if (known) {
                        if (!cur.text.empty()) p.runs.push_back(cur);
                        cur = next;
                        k = e;
                        continue;
                    }
                }
            }
            cur.text += c;
        }
        if (!cur.text.empty()) p.runs.push_back(cur);
        p.normalize();
        out.push_back(p);
    }
    return out;
}
std::string writeText(const std::vector<Para>& paras) {
    std::string o;
    for (auto& p : paras) {
        if (!o.empty()) o += "\r\n";
        if (p.tag != "Body Text") o += "@" + upperA(p.tag) + " = ";
        Run style;
        for (auto& r : p.runs) {
            if (!r.sameStyle(style)) {
                if (!r.bold && !r.italic && !r.underline) o += "<D>";
                else {
                    if (style.bold || style.italic || style.underline) o += "<D>";
                    if (r.bold && r.italic) o += "<BI>";
                    else if (r.bold) o += "<B>";
                    else if (r.italic) o += "<I>";
                    if (r.underline) o += "<U>";
                }
                style = r;
            }
            std::u32string t;
            for (char32_t c : r.text) {
                if (c == U'<') t += U"<<";
                else t += c;
            }
            o += toUtf8(t);
        }
        if (style.bold || style.italic || style.underline) o += "<D>";
        o += "\r\n";
    }
    return o;
}

bool readFile(const std::string& path, std::string& out) {
#ifdef _WIN32
    FILE* f = _wfopen(utf8ToW(path).c_str(), L"rb");
#else
    FILE* f = std::fopen(path.c_str(), "rb");
#endif
    if (!f) return false;
    out.clear();
    char buf[16384];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}
bool writeFile(const std::string& path, const std::string& data) {
#ifdef _WIN32
    FILE* f = _wfopen(utf8ToW(path).c_str(), L"wb");
#else
    FILE* f = std::fopen(path.c_str(), "wb");
#endif
    if (!f) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return std::fclose(f) == 0 && ok;
}
std::string dirOf(const std::string& p) {
    size_t i = p.find_last_of("\\/");
    return i == std::string::npos ? "" : p.substr(0, i);
}
std::string baseName(const std::string& p) {
    size_t i = p.find_last_of("\\/");
    return i == std::string::npos ? p : p.substr(i + 1);
}
std::string relPath(const std::string& p, const std::string& dir) {
    if (!dir.empty() && p.size() > dir.size() + 1 && lowerA(p.substr(0, dir.size())) == lowerA(dir) &&
        (p[dir.size()] == '\\' || p[dir.size()] == '/'))
        return p.substr(dir.size() + 1);
    return p;
}
static std::string joinP(const std::string& dir, const std::string& name) {
    if (name.empty()) return name;
    if (name.find(':') != std::string::npos || name[0] == '\\' || name[0] == '/' || dir.empty()) return name;
#ifdef _WIN32
    return dir + "\\" + name;
#else
    return dir + "/" + name;
#endif
}
bool loadArticle(Article& a, const std::string& path, std::string& err) {
    std::string data;
    if (!readFile(path, data)) {
        err = "Can't read " + path;
        return false;
    }
    a.paras = parseText(data);
    if (a.paras.empty()) a.paras.push_back(Para());
    a.path = path;
    a.dirty = false;
    return true;
}
bool saveArticle(const Article& a, const std::string& path, std::string& err) {
    if (!writeFile(path, writeText(a.paras))) {
        err = "Can't write " + path;
        return false;
    }
    return true;
}

// ------------------------------------------------------------------ style sheet files
static std::string num(double v) {
    char b[32];
    snprintf(b, sizeof b, "%g", v);
    return b;
}
std::string writeStyle(const StyleSheet& s) {
    std::ostringstream o;
    o << "; Ventura Publisher style sheet (RetroWrite)\r\n[Page]\r\nName=" << s.name << "\r\nWidth=" << num(s.pageW) << "\r\nHeight=" << num(s.pageH)
      << "\r\nMargins=" << num(s.marginL) << "," << num(s.marginR) << "," << num(s.marginT) << "," << num(s.marginB)
      << "\r\nColumns=" << s.columns << "\r\nGutter=" << num(s.gutter) << "\r\n";
    for (auto& t : s.tags) {
        o << "\r\n[Tag " << t.name << "]\r\nFont=" << t.face << "\r\nSize=" << num(t.size) << "\r\nStyle="
          << (t.bold ? "B" : "") << (t.italic ? "I" : "") << (t.underline ? "U" : "") << "\r\nAlign=" << alignName(t.align)
          << "\r\nSpace=" << num(t.above) << "," << num(t.below) << "\r\nLeading=" << num(t.leading) << "\r\nIndent=" << num(t.indent) << ","
          << num(t.left) << "," << num(t.right) << "\r\nBreak=" << (t.pageBreak ? "Page" : "None") << "\r\nRules="
          << (t.ruleAbove ? "Above" : "") << (t.ruleAbove && t.ruleBelow ? "," : "") << (t.ruleBelow ? "Below" : "")
          << "\r\nBullet=" << (t.bullet ? "Yes" : "No") << "\r\n";
    }
    return o.str();
}
static std::vector<double> nums(const std::string& v) {
    std::vector<double> r;
    std::stringstream ss(v);
    std::string x;
    while (std::getline(ss, x, ',')) r.push_back(std::atof(x.c_str()));
    return r;
}
bool parseStyle(const std::string& text, StyleSheet& s, std::string& err) {
    s = StyleSheet();
    s.tags.clear();
    std::stringstream in(text);
    std::string line, section;
    Tag* t = nullptr;
    int ln = 0;
    while (std::getline(in, line)) {
        ++ln;
        line = trimA(line);
        if (line.empty() || line[0] == ';') continue;
        if (line[0] == '[') {
            section = line.substr(1, line.find(']') - 1);
            t = nullptr;
            if (lowerA(section.substr(0, 4)) == "tag ") {
                Tag g;
                g.name = trimA(section.substr(4));
                s.tags.push_back(g);
                t = &s.tags.back();
            }
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            err = "line " + std::to_string(ln) + ": expected Name=Value";
            return false;
        }
        std::string k = lowerA(trimA(line.substr(0, eq))), v = trimA(line.substr(eq + 1));
        if (!t) {
            if (k == "name") s.name = v;
            else if (k == "width") s.pageW = std::atof(v.c_str());
            else if (k == "height") s.pageH = std::atof(v.c_str());
            else if (k == "margins") {
                auto n = nums(v);
                if (n.size() == 4) s.marginL = n[0], s.marginR = n[1], s.marginT = n[2], s.marginB = n[3];
            } else if (k == "columns") s.columns = std::clamp(std::atoi(v.c_str()), 1, 8);
            else if (k == "gutter") s.gutter = std::atof(v.c_str());
            continue;
        }
        if (k == "font") t->face = v;
        else if (k == "size") t->size = std::max(2.0, std::atof(v.c_str()));
        else if (k == "style") {
            std::string u = upperA(v);
            t->bold = u.find('B') != std::string::npos;
            t->italic = u.find('I') != std::string::npos;
            t->underline = u.find('U') != std::string::npos;
        } else if (k == "align") {
            std::string l = lowerA(v);
            t->align = l[0] == 'c' ? VA_CENTER : l[0] == 'r' ? VA_RIGHT : l[0] == 'j' ? VA_JUSTIFY : VA_LEFT;
        } else if (k == "space") {
            auto n = nums(v);
            if (n.size() >= 2) t->above = n[0], t->below = n[1];
        } else if (k == "leading") t->leading = std::atof(v.c_str());
        else if (k == "indent") {
            auto n = nums(v);
            if (n.size() >= 1) t->indent = n[0];
            if (n.size() >= 3) t->left = n[1], t->right = n[2];
        } else if (k == "break") t->pageBreak = lowerA(v) == "page";
        else if (k == "rules") {
            std::string l = lowerA(v);
            t->ruleAbove = l.find("above") != std::string::npos;
            t->ruleBelow = l.find("below") != std::string::npos;
        } else if (k == "bullet") t->bullet = lowerA(v) == "yes";
    }
    if (s.tags.empty()) s.tags = StyleSheet::defaults().tags;
    if (s.find("Body Text") < 0) s.tags.insert(s.tags.begin(), Tag());
    return true;
}

// ------------------------------------------------------------------ chapter files
std::string writeChapter(const Chapter& c) {
    std::string dir = dirOf(c.path);
    std::ostringstream o;
    o << "; Ventura Publisher chapter (RetroWrite)\r\n[Chapter]\r\nStyle=" << relPath(c.styPath, dir) << "\r\nMain=" << c.main
      << "\r\nFirstPage=" << c.firstPage << "\r\n";
    if (c.headers) o << "Header=" << c.header[0] << "|" << c.header[1] << "|" << c.header[2] << "\r\n";
    if (c.footers) o << "Footer=" << c.footer[0] << "|" << c.footer[1] << "|" << c.footer[2] << "\r\n";
    for (auto& a : c.articles) o << "Text=" << a.name << "|" << relPath(a.path, dir) << "\r\n";
    for (auto& f : c.frames) {
        o << "\r\n[Frame]\r\nPage=" << f.page + 1 << "\r\nBox=" << num(f.x) << "," << num(f.y) << "," << num(f.w) << "," << num(f.h) << "\r\n";
        if (!f.article.empty()) o << "Text=" << f.article << "\r\n";
        if (!f.picture.empty()) o << "Picture=" << relPath(f.picture, dir) << "\r\n";
        o << "Runaround=" << (f.runaround ? "Yes" : "No") << "\r\nBorder=" << (f.border ? "Yes" : "No") << "\r\nPadding=" << num(f.pad) << "\r\n";
    }
    for (auto& g : c.graphics) {
        static const char* k[] = {"Line", "Box", "Circle"};
        o << "\r\n[Graphic]\r\nPage=" << g.page + 1 << "\r\nKind=" << k[g.kind] << "\r\nAt=" << num(g.x1) << "," << num(g.y1) << "," << num(g.x2) << ","
          << num(g.y2) << "\r\nWidth=" << num(g.width) << "\r\nFill=" << (g.fill ? "Yes" : "No") << "\r\n";
    }
    return o.str();
}
static void splitBar(const std::string& v, std::string out[3]) {
    size_t a = v.find('|'), b = a == std::string::npos ? std::string::npos : v.find('|', a + 1);
    out[0] = v.substr(0, a);
    out[1] = a == std::string::npos ? "" : v.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1);
    out[2] = b == std::string::npos ? "" : v.substr(b + 1);
}
bool parseChapter(const std::string& text, const std::string& dir, Chapter& c, std::string& err) {
    std::stringstream in(text);
    std::string line, section;
    int ln = 0;
    Frame* f = nullptr;
    Graphic* g = nullptr;
    c.articles.clear();
    c.frames.clear();
    c.graphics.clear();
    c.headers = c.footers = false;
    // frames and graphics are added after reading (pointers into growing vectors)
    std::vector<Frame> frames;
    std::vector<Graphic> graphics;
    while (std::getline(in, line)) {
        ++ln;
        line = trimA(line);
        if (line.empty() || line[0] == ';') continue;
        if (line[0] == '[') {
            section = lowerA(line.substr(1, line.find(']') - 1));
            f = nullptr;
            g = nullptr;
            if (section == "frame") {
                frames.emplace_back();
                f = &frames.back();
            } else if (section == "graphic") {
                graphics.emplace_back();
                g = &graphics.back();
            }
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            err = "line " + std::to_string(ln) + ": expected Name=Value";
            return false;
        }
        std::string k = lowerA(trimA(line.substr(0, eq))), v = trimA(line.substr(eq + 1));
        if (f) {
            if (k == "page") f->page = std::max(0, std::atoi(v.c_str()) - 1);
            else if (k == "box") {
                auto n = nums(v);
                if (n.size() == 4) f->x = n[0], f->y = n[1], f->w = n[2], f->h = n[3];
            } else if (k == "text") f->article = v;
            else if (k == "picture") f->picture = joinP(dir, v);
            else if (k == "runaround") f->runaround = lowerA(v) == "yes";
            else if (k == "border") f->border = lowerA(v) == "yes";
            else if (k == "padding") f->pad = std::atof(v.c_str());
            continue;
        }
        if (g) {
            if (k == "page") g->page = std::max(0, std::atoi(v.c_str()) - 1);
            else if (k == "kind") {
                std::string l = lowerA(v);
                g->kind = l == "line" ? Graphic::LINE : l == "circle" ? Graphic::CIRCLE : Graphic::BOX;
            } else if (k == "at") {
                auto n = nums(v);
                if (n.size() == 4) g->x1 = n[0], g->y1 = n[1], g->x2 = n[2], g->y2 = n[3];
            } else if (k == "width") g->width = std::atof(v.c_str());
            else if (k == "fill") g->fill = lowerA(v) == "yes";
            continue;
        }
        if (k == "style") c.styPath = joinP(dir, v);
        else if (k == "main") c.main = v;
        else if (k == "firstpage") c.firstPage = std::max(1, std::atoi(v.c_str()));
        else if (k == "header") {
            c.headers = true;
            splitBar(v, c.header);
        } else if (k == "footer") {
            c.footers = true;
            splitBar(v, c.footer);
        } else if (k == "text") {
            std::string n[3];
            splitBar(v, n);
            Article a;
            a.name = n[0];
            a.path = joinP(dir, n[1].empty() ? n[0] : n[1]);
            c.articles.push_back(a);
        }
    }
    c.frames = frames;
    c.graphics = graphics;
    return true;
}

}  // namespace vp
