// games.cpp - the Games folder of the OS/2 desktop: Klondike Solitaire, Reversi, Scramble,
// Mahjongg Solitaire and OS/2 Chess, each a window on the PmDesk (render/pm/pmdesk.h).
//
// Nothing here touches the host system: the games draw on the Canvas and take the keyboard and
// mouse as every PmWin does, so they build unchanged for Windows and Linux. Cards, tiles and
// chess pieces are drawn from the little bitmaps below.
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "pmdesk.h"

std::unique_ptr<PmWin> makeOs2Game(const std::string& kind);

namespace {

const int kF2 = 0x71, kF3 = 0x72, kBack = 0x08, kEsc = 0x1B;
const uint32_t kFelt = 0x007040, kCardBack = 0x2040A0, kRed = 0xC00000, kInk = 0x000000, kGold = 0xE8C000;

std::mt19937& rng() {
    static std::mt19937 g((unsigned)std::time(nullptr) ^ 0x5EEDu);
    return g;
}
std::u32string num(long long v) {
    std::string s = std::to_string(v);
    return std::u32string(s.begin(), s.end());
}
// a bitmap given as rows of text ('#' = set), drawn in a box of w x h device pixels
void drawBits(Canvas& c, const char* const* rows, int n, int x, int y, int w, int h, uint32_t rgb) {
    int cols = 0;
    while (rows[0][cols]) ++cols;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < cols; ++i)
            if (rows[j][i] == '#') {
                int x0 = x + i * w / cols, x1 = x + (i + 1) * w / cols, y0 = y + j * h / n, y1 = y + (j + 1) * h / n;
                c.fill(x0, y0, std::max(1, x1 - x0), std::max(1, y1 - y0), rgb);
            }
}
struct GameWin : PmWin {
    void tell(const std::u32string& t, const std::u32string& s) {
        dlg = pmMessageBox(t, s, {U"OK"}, [](int) {});
    }
    uint32_t clientColor() const override { return kFelt; }
};

// ================================================================ Klondike Solitaire
const char* const kSuit[4][7] = {
    {"...#...", "..###..", ".#####.", "#######", "#######", "##.#.##", "..###.."},   // spade
    {".##.##.", "#######", "#######", "#######", ".#####.", "..###..", "...#..."},   // heart
    {"...#...", "..###..", ".#####.", "#######", ".#####.", "..###..", "...#..."},   // diamond
    {"..###..", "..###..", "#######", "#######", "##.#.##", "...#...", "..###.."},   // club
};
struct Card {
    int rank = 1, suit = 0;  // rank 1 (ace) .. 13 (king); suits 0 spade, 1 heart, 2 diamond, 3 club
    bool up = false;
    bool red() const { return suit == 1 || suit == 2; }
};
struct KlondikeWin : GameWin {
    // piles: 0 stock, 1 waste, 2..5 foundations, 6..12 tableau
    std::array<std::vector<Card>, 13> p;
    struct Snapshot { std::array<std::vector<Card>, 13> p; int moves; };
    std::vector<Snapshot> undo;
    bool draw3 = false, won = false;
    int selPile = -1, selIdx = -1, moves = 0;
    struct Spot { PmRect r; int pile, idx; };
    std::vector<Spot> spots;  // last paint, back to front

    KlondikeWin() {
        title = U"Klondike Solitaire";
        kind = "klondike";
        r = {-1, -1, 620, 470};
        minW = 420;
        minH = 330;
        mb.menus = {{U"~Game", {{U"~New game", 1, U"F2"}, {U"~Undo", 2, U"Backspace"}, {U"~Finish", 3},
                                {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                    {U"~Options", {{U"Draw ~three cards", 4}}}};
        mb.onOpen = [this](int m) {
            if (m == 1) mb.menus[1].items[0].checked = draw3;
            if (m == 0) mb.menus[0].items[1].disabled = undo.empty();
        };
        deal();
    }
    void deal() {
        for (auto& v : p) v.clear();
        std::vector<Card> deck;
        for (int s = 0; s < 4; ++s)
            for (int rk = 1; rk <= 13; ++rk) deck.push_back(Card{rk, s, false});
        std::shuffle(deck.begin(), deck.end(), rng());
        for (int t = 0; t < 7; ++t)
            for (int k = 0; k <= t; ++k) {
                Card cd = deck.back();
                deck.pop_back();
                cd.up = k == t;
                p[6 + t].push_back(cd);
            }
        p[0] = deck;
        undo.clear();
        selPile = -1;
        moves = 0;
        won = false;
    }
    void save() {
        undo.push_back(Snapshot{p, moves});
        if (undo.size() > 300) undo.erase(undo.begin());
    }
    std::u32string frameTitle() const override { return moves ? title + U" - moves: " + num(moves) : title; }

    bool canFound(const Card& cd, int f) const {
        const auto& v = p[2 + f];
        if (v.empty()) return cd.rank == 1;
        return v.back().suit == cd.suit && v.back().rank + 1 == cd.rank;
    }
    bool canTab(const Card& cd, int t) const {
        const auto& v = p[6 + t];
        if (v.empty()) return cd.rank == 13;
        return v.back().up && v.back().red() != cd.red() && v.back().rank == cd.rank + 1;
    }
    void afterMove() {
        ++moves;
        for (int t = 0; t < 7; ++t)
            if (!p[6 + t].empty() && !p[6 + t].back().up) p[6 + t].back().up = true;
        selPile = -1;
        bool all = true;
        for (int f = 0; f < 4; ++f) all = all && p[2 + f].size() == 13;
        if (all && !won) {
            won = true;
            tell(U"Klondike Solitaire", U"You won in " + num(moves) + U" moves.\n\nGame > New game deals again.");
        }
    }
    bool toFoundation(int pile) {
        if (p[pile].empty() || !p[pile].back().up) return false;
        for (int f = 0; f < 4; ++f)
            if (canFound(p[pile].back(), f)) {
                save();
                p[2 + f].push_back(p[pile].back());
                p[pile].pop_back();
                afterMove();
                return true;
            }
        return false;
    }
    void finish() {  // everything that can go up, goes up
        for (bool again = true; again;) {
            again = false;
            for (int pile : {1, 6, 7, 8, 9, 10, 11, 12})
                if (toFoundation(pile)) again = true;
        }
    }
    void clickStock() {
        save();
        if (p[0].empty()) {
            while (!p[1].empty()) {
                Card cd = p[1].back();
                p[1].pop_back();
                cd.up = false;
                p[0].push_back(cd);
            }
        } else
            for (int k = 0; k < (draw3 ? 3 : 1) && !p[0].empty(); ++k) {
                Card cd = p[0].back();
                p[0].pop_back();
                cd.up = true;
                p[1].push_back(cd);
            }
        ++moves;
        selPile = -1;
    }
    bool tryMove(int from, int idx, int to) {
        if (from == to || from < 0 || p[from].empty()) return false;
        const Card& lead = p[from][idx];
        int count = (int)p[from].size() - idx;
        if (to >= 2 && to <= 5) {
            if (count != 1 || !canFound(lead, to - 2)) return false;
        } else if (to >= 6) {
            if (!canTab(lead, to - 6)) return false;
        } else return false;
        save();
        p[to].insert(p[to].end(), p[from].begin() + idx, p[from].end());
        p[from].erase(p[from].begin() + idx, p[from].end());
        afterMove();
        return true;
    }

    void drawCard(Canvas& c, PmRect q, const Card* cd, bool selected) {
        if (!cd) {  // an empty place
            c.frame(q.x, q.y, q.w, q.h, 0x005030, std::max(1, c.S(1)));
            return;
        }
        c.fill(q.x, q.y, q.w, q.h, cd->up ? PM_WHITE : kCardBack);
        c.frame(q.x, q.y, q.w, q.h, kInk);
        if (!cd->up) {
            int m = std::max(2, q.w / 10);
            c.frame(q.x + m, q.y + m, q.w - 2 * m, q.h - 2 * m, PM_WHITE);
            for (int k = q.y + 2 * m; k < q.y + q.h - 2 * m; k += std::max(3, m)) c.fill(q.x + 2 * m, k, q.w - 4 * m, 1, 0x8098D8);
        } else {
            static const char32_t* names[] = {U"", U"A", U"2", U"3", U"4", U"5", U"6", U"7", U"8", U"9", U"10", U"J", U"Q", U"K"};
            uint32_t ink = cd->red() ? kRed : kInk;
            int fh = c.fontHeight(PMF_SYSTEM_BOLD), s = std::max(7, q.w / 5);
            c.text(q.x + c.S(3), q.y + c.S(1), names[cd->rank], PMF_SYSTEM_BOLD, ink);
            drawBits(c, kSuit[cd->suit], 7, q.x + q.w - s - c.S(3), q.y + c.S(3), s, s, ink);
            int big = std::min(q.w, q.h) * 2 / 5;
            if (q.h > fh + big + c.S(6)) drawBits(c, kSuit[cd->suit], 7, q.x + (q.w - big) / 2, q.y + fh + (q.h - fh - big) / 2, big, big, ink);
        }
        if (selected) {
            c.frame(q.x, q.y, q.w, q.h, kGold, std::max(2, c.S(2)));
        }
    }
    void paint(Canvas& c, PmRect cl, bool) override {
        spots.clear();
        int gap = std::max(4, cl.w / 70);
        int cw = (cl.w - 8 * gap) / 7, ch = cw * 7 / 5;
        if (ch > (cl.h - 3 * gap) * 2 / 7) {
            ch = (cl.h - 3 * gap) * 2 / 7;
            cw = ch * 5 / 7;
        }
        int left = cl.x + (cl.w - 7 * cw - 6 * gap) / 2, top = cl.y + gap;
        auto col = [&](int i) { return left + i * (cw + gap); };
        c.clip(cl.x, cl.y, cl.w, cl.h);
        // stock, waste, foundations
        PmRect s0{col(0), top, cw, ch};
        drawCard(c, s0, p[0].empty() ? nullptr : &p[0].back(), false);
        spots.push_back({s0, 0, -1});
        PmRect s1{col(1), top, cw, ch};
        int shown = draw3 ? std::min<int>(3, (int)p[1].size()) : std::min<int>(1, (int)p[1].size());
        if (p[1].empty()) drawCard(c, s1, nullptr, false);
        for (int k = 0; k < shown; ++k) {
            int idx = (int)p[1].size() - shown + k;
            PmRect q{s1.x + k * cw / 4, top, cw, ch};
            drawCard(c, q, &p[1][idx], selPile == 1 && idx == (int)p[1].size() - 1);
            if (idx == (int)p[1].size() - 1) spots.push_back({q, 1, idx});
        }
        for (int f = 0; f < 4; ++f) {
            PmRect q{col(3 + f), top, cw, ch};
            drawCard(c, q, p[2 + f].empty() ? nullptr : &p[2 + f].back(), false);
            spots.push_back({q, 2 + f, (int)p[2 + f].size() - 1});
        }
        // the tableau, fanned downwards (closer together when a column gets long)
        int ty = top + ch + gap, room = cl.y + cl.h - gap - ty - ch;
        for (int t = 0; t < 7; ++t) {
            const auto& v = p[6 + t];
            PmRect base{col(t), ty, cw, ch};
            if (v.empty()) {
                drawCard(c, base, nullptr, false);
                spots.push_back({base, 6 + t, -1});
                continue;
            }
            int downs = 0, ups = 0;
            for (const Card& cd : v) (cd.up ? ups : downs)++;
            int stepUp = std::max(c.S(14), c.fontHeight(PMF_SYSTEM_BOLD) + c.S(2)), stepDown = std::max(3, stepUp / 3);
            int need = downs * stepDown + std::max(0, ups - 1) * stepUp;
            if (need > room && need > 0) {
                stepUp = std::max(6, stepUp * room / need);
                stepDown = std::max(2, stepDown * room / need);
            }
            int y = ty;
            for (int k = 0; k < (int)v.size(); ++k) {
                PmRect q{col(t), y, cw, ch};
                drawCard(c, q, &v[k], selPile == 6 + t && k >= selIdx);
                spots.push_back({q, 6 + t, k});
                y += v[k].up ? stepUp : stepDown;
            }
        }
        c.unclip();
    }
    const Spot* spotAt(int x, int y) const {
        for (size_t i = spots.size(); i-- > 0;)
            if (spots[i].r.in(x, y)) return &spots[i];
        return nullptr;
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev == ME_RDOWN) {
            finish();
            return;
        }
        if (ev != ME_DOWN && ev != ME_DBL) return;
        const Spot* s = spotAt(x, y);
        if (!s) {
            selPile = -1;
            return;
        }
        if (s->pile == 0) {
            clickStock();
            return;
        }
        if (ev == ME_DBL && (s->pile == 1 || s->pile >= 6) && s->idx == (int)p[s->pile].size() - 1) {
            selPile = -1;
            toFoundation(s->pile);
            return;
        }
        if (selPile >= 0) {
            if (tryMove(selPile, selIdx, s->pile)) return;
            if (s->pile == selPile) {
                selPile = -1;
                return;
            }
        }
        // pick up: the top of the waste, a face-up run in the tableau, or the top of a foundation
        if (s->idx >= 0 && s->idx < (int)p[s->pile].size() && p[s->pile][s->idx].up) {
            selPile = s->pile;
            selIdx = s->pile >= 6 ? s->idx : (int)p[s->pile].size() - 1;
        } else selPile = -1;
    }
    bool key(const Key& k) override {
        if (k.vk == kF2) command(1);
        else if (k.vk == kBack) command(2);
        else if (k.vk == kF3) command(9);
        else return false;
        return true;
    }
    void command(int id) override {
        if (id == 1) deal();
        if (id == 2 && !undo.empty()) {
            p = undo.back().p;
            moves = undo.back().moves;
            undo.pop_back();
            selPile = -1;
        }
        if (id == 3) finish();
        if (id == 4) draw3 = !draw3;
        if (id == 9) wantClose = true;
    }
};

// ================================================================ Reversi
struct ReversiWin : GameWin {
    int b[64];        // 0 empty, 1 the player (red), 2 the computer (blue)
    int level = 2, turn = 1, hint = -1;
    bool over = false;
    int ticks = 0;
    PmRect board;
    std::vector<std::array<int, 64>> undo;

    ReversiWin() {
        title = U"Reversi";
        kind = "reversi";
        r = {-1, -1, 430, 480};
        minW = 280;
        minH = 320;
        mb.menus = {{U"~Game", {{U"~New game", 1, U"F2"}, {U"~Undo", 2, U"Backspace"}, {U"~Hint", 3, U"H"},
                                {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                    {U"~Level", {{U"~Beginner", 11}, {U"~Novice", 12}, {U"~Expert", 13}}}};
        mb.onOpen = [this](int m) {
            if (m == 1)
                for (int i = 0; i < 3; ++i) mb.menus[1].items[i].checked = level == i + 1;
        };
        reset();
    }
    void reset() {
        std::fill(b, b + 64, 0);
        b[27] = b[36] = 2;
        b[28] = b[35] = 1;
        turn = 1;
        over = false;
        hint = -1;
        undo.clear();
    }
    static int flips(const int* bd, int sq, int who, int* out) {
        if (bd[sq]) return 0;
        int n = 0, x0 = sq % 8, y0 = sq / 8;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                int x = x0 + dx, y = y0 + dy, run = 0, tmp[8];
                while (x >= 0 && x < 8 && y >= 0 && y < 8 && bd[y * 8 + x] == 3 - who) {
                    tmp[run++] = y * 8 + x;
                    x += dx;
                    y += dy;
                }
                if (run && x >= 0 && x < 8 && y >= 0 && y < 8 && bd[y * 8 + x] == who)
                    for (int k = 0; k < run; ++k) {
                        if (out) out[n] = tmp[k];
                        ++n;
                    }
            }
        return n;
    }
    static bool anyMove(const int* bd, int who) {
        for (int i = 0; i < 64; ++i)
            if (flips(bd, i, who, nullptr)) return true;
        return false;
    }
    static void play(int* bd, int sq, int who) {
        int f[32], n = flips(bd, sq, who, f);
        for (int k = 0; k < n; ++k) bd[f[k]] = who;
        bd[sq] = who;
    }
    static int score(const int* bd, int who) {
        static const int w[64] = {120, -20, 20, 5, 5, 20, -20, 120, -20, -40, -5, -5, -5, -5, -40, -20, 20, -5, 15, 3, 3, 15, -5, 20,
                                  5,   -5,  3,  3, 3, 3,  -5,  5,   5,   -5,  3,  3,  3,  3,  -5,  5,   20, -5, 15, 3, 3, 15, -5, 20,
                                  -20, -40, -5, -5, -5, -5, -40, -20, 120, -20, 20, 5, 5, 20, -20, 120};
        int s = 0, filled = 0;
        for (int i = 0; i < 64; ++i) {
            if (bd[i]) ++filled;
            if (bd[i] == who) s += w[i];
            else if (bd[i]) s -= w[i];
        }
        if (filled > 54) {  // near the end only the count matters
            s = 0;
            for (int i = 0; i < 64; ++i) s += bd[i] == who ? 10 : bd[i] ? -10 : 0;
        }
        return s;
    }
    static int search(const int* bd, int who, int depth, int alpha, int beta, int* best) {
        if (depth == 0) return score(bd, who);
        bool moved = false;
        for (int i = 0; i < 64; ++i) {
            if (!flips(bd, i, who, nullptr)) continue;
            moved = true;
            int nb[64];
            std::copy(bd, bd + 64, nb);
            play(nb, i, who);
            int v = -search(nb, 3 - who, depth - 1, -beta, -alpha, nullptr);
            if (v > alpha) {
                alpha = v;
                if (best) *best = i;
            }
            if (alpha >= beta) break;
        }
        if (!moved) return anyMove(bd, 3 - who) ? -search(bd, 3 - who, depth - 1, -beta, -alpha, nullptr) : score(bd, who) * 4;
        return alpha;
    }
    int bestFor(int who, int depth) {
        int best = -1;
        search(b, who, depth, -1000000, 1000000, &best);
        return best;
    }
    void count(int& me, int& it) const {
        me = it = 0;
        for (int v : b) (v == 1 ? me : v == 2 ? it : me) += v ? 1 : 0;
    }
    void endCheck() {
        if (anyMove(b, turn)) return;
        if (anyMove(b, 3 - turn)) {
            turn = 3 - turn;  // a pass
            return;
        }
        over = true;
        int me, it;
        count(me, it);
        tell(U"Reversi", (me > it ? U"You win, " : me < it ? U"The computer wins, " : U"A draw, ") + num(me) + U" to " + num(it) + U".");
    }
    void tick() override {
        if (over || turn != 2 || dlg) return;
        if (++ticks < 2) return;  // a moment to see the player's move
        ticks = 0;
        int sq = bestFor(2, level == 1 ? 1 : level == 2 ? 3 : 5);
        if (sq >= 0) play(b, sq, 2);
        turn = 1;
        endCheck();
    }
    std::u32string frameTitle() const override {
        int me, it;
        count(me, it);
        return U"Reversi - you " + num(me) + U", computer " + num(it);
    }
    void paint(Canvas& c, PmRect cl, bool) override {
        int pad = c.S(10), fh = c.fontHeight(PMF_SYSTEM);
        int side = std::min(cl.w - 2 * pad, cl.h - 2 * pad - fh - c.S(4));
        side -= side % 8;
        board = {cl.x + (cl.w - side) / 2, cl.y + pad, side, side};
        int q = side / 8;
        c.fill(board.x - 2, board.y - 2, side + 4, side + 4, kInk);
        for (int i = 0; i < 64; ++i) {
            int x = board.x + (i % 8) * q, y = board.y + (i / 8) * q;
            c.fill(x + 1, y + 1, q - 1, q - 1, i == hint ? 0x60C080 : 0x00A060);
            if (b[i]) {
                uint32_t body = b[i] == 1 ? 0xD02020 : 0x2030C0, lite = b[i] == 1 ? 0xFF8080 : 0x8090FF;
                int m = std::max(2, q / 8), d = q - 2 * m;
                for (int j = 0; j < d; ++j) {  // a disc, row by row
                    double t = (j + 0.5) / d * 2 - 1;
                    int half = (int)(std::sqrt(std::max(0.0, 1 - t * t)) * d / 2);
                    c.fill(x + q / 2 - half, y + m + j, 2 * half, 1, body);
                    if (j > d / 6 && j < d / 3 && half > d / 4) c.fill(x + q / 2 - half / 2, y + m + j, half / 2, 1, lite);
                }
            } else if (turn == 1 && !over && flips(b, i, 1, nullptr)) {
                c.fill(x + q / 2 - q / 12, y + q / 2 - q / 12, q / 6, q / 6, 0x008850);  // where you can go
            }
        }
        std::u32string st = over ? U"Game over. F2 starts a new game." : turn == 1 ? U"Your move (red)." : U"The computer is thinking...";
        c.text(board.x, board.y + side + c.S(6), st, PMF_SYSTEM, PM_WHITE);
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN || over || turn != 1 || !board.in(x, y)) return;
        int q = board.w / 8, sq = (y - board.y) / q * 8 + (x - board.x) / q;
        if (sq < 0 || sq > 63 || !flips(b, sq, 1, nullptr)) return;
        std::array<int, 64> snap;
        std::copy(b, b + 64, snap.begin());
        undo.push_back(snap);
        play(b, sq, 1);
        hint = -1;
        turn = 2;
        ticks = 0;
        endCheck();
    }
    bool key(const Key& k) override {
        if (k.vk == kF2) command(1);
        else if (k.vk == kBack) command(2);
        else if (k.vk == 'H') command(3);
        else if (k.vk == kF3) command(9);
        else return false;
        return true;
    }
    void command(int id) override {
        if (id == 1) reset();
        if (id == 2 && !undo.empty()) {
            std::copy(undo.back().begin(), undo.back().end(), b);
            undo.pop_back();
            turn = 1;
            over = false;
            hint = -1;
        }
        if (id == 3 && turn == 1 && !over) hint = bestFor(1, 3);
        if (id >= 11 && id <= 13) level = id - 10;
        if (id == 9) wantClose = true;
    }
};

// ================================================================ Scramble (the sliding-tile puzzle)
struct ScrambleWin : GameWin {
    int t[16];  // 0 = the gap
    int moves = 0;
    PmRect board;
    ScrambleWin() {
        title = U"Scramble";
        kind = "scramble";
        r = {-1, -1, 330, 380};
        minW = 220;
        minH = 260;
        mb.menus = {{U"~Game", {{U"~Scramble", 1, U"F2"}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}}};
        for (int i = 0; i < 16; ++i) t[i] = (i + 1) % 16;
        shuffle();
    }
    void shuffle() {  // by sliding at random from the solved position, so it can always be solved
        for (int i = 0; i < 16; ++i) t[i] = (i + 1) % 16;
        int gap = 15, last = -1;
        for (int n = 0; n < 400; ++n) {
            int opts[4], k = 0;
            if (gap % 4 > 0) opts[k++] = gap - 1;
            if (gap % 4 < 3) opts[k++] = gap + 1;
            if (gap >= 4) opts[k++] = gap - 4;
            if (gap < 12) opts[k++] = gap + 4;
            int to = opts[rng()() % (unsigned)k];
            if (to == last) continue;
            std::swap(t[gap], t[to]);
            last = gap;
            gap = to;
        }
        moves = 0;
    }
    bool solved() const {
        for (int i = 0; i < 16; ++i)
            if (t[i] != (i + 1) % 16) return false;
        return true;
    }
    void slide(int sq) {  // the whole run between the tile and the gap moves, as on the real thing
        int gap = (int)(std::find(t, t + 16, 0) - t);
        if (sq == gap) return;
        int step = 0;
        if (sq / 4 == gap / 4) step = sq < gap ? -1 : 1;
        else if (sq % 4 == gap % 4) step = sq < gap ? -4 : 4;
        else return;
        while (gap != sq) {
            std::swap(t[gap], t[gap + step]);
            gap += step;
        }
        ++moves;
        if (solved()) tell(U"Scramble", U"In order again, in " + num(moves) + U" moves.");
    }
    std::u32string frameTitle() const override { return moves ? title + U" - moves: " + num(moves) : title; }
    uint32_t clientColor() const override { return PM_PALEGRAY; }
    void paint(Canvas& c, PmRect cl, bool) override {
        int pad = c.S(12), side = std::min(cl.w, cl.h) - 2 * pad;
        side -= side % 4;
        board = {cl.x + (cl.w - side) / 2, cl.y + (cl.h - side) / 2, side, side};
        c.fill(board.x - 3, board.y - 3, side + 6, side + 6, PM_DARKGRAY);
        int q = side / 4, big = c.createFont(L"Tahoma", 20, true, false, false);
        for (int i = 0; i < 16; ++i) {
            if (!t[i]) continue;
            int x = board.x + (i % 4) * q, y = board.y + (i / 4) * q;
            c.fill(x + 1, y + 1, q - 2, q - 2, (t[i] + (t[i] - 1) / 4) % 2 ? 0xF0F0E0 : 0xD04030);
            c.bevel(x + 1, y + 1, q - 2, q - 2, true, 2);
            c.textCentered(x, y + (q - c.fontHeight(big)) / 2, q, num(t[i]), big, (t[i] + (t[i] - 1) / 4) % 2 ? kInk : PM_WHITE);
        }
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN || !board.in(x, y)) return;
        int q = board.w / 4;
        slide((y - board.y) / q * 4 + (x - board.x) / q);
    }
    bool key(const Key& k) override {
        int gap = (int)(std::find(t, t + 16, 0) - t);
        if (k.vk == kF2) shuffle();
        else if (k.vk == kF3) wantClose = true;
        else if (k.vk == 0x25 && gap % 4 < 3) slide(gap + 1);   // the arrows move a tile into the gap
        else if (k.vk == 0x27 && gap % 4 > 0) slide(gap - 1);
        else if (k.vk == 0x26 && gap < 12) slide(gap + 4);
        else if (k.vk == 0x28 && gap >= 4) slide(gap - 4);
        else return false;
        return true;
    }
    void command(int id) override {
        if (id == 1) shuffle();
        if (id == 9) wantClose = true;
    }
};

// ================================================================ Mahjongg Solitaire
// 144 tiles in the classic "turtle": positions in half-tile units, five layers.
struct MahjonggWin : GameWin {
    struct Tile { int x, y, z, face; bool gone; };
    std::vector<Tile> t;
    std::vector<std::pair<int, int>> undo;
    int sel = -1, hintA = -1, hintB = -1;
    std::vector<std::pair<PmRect, int>> spots;

    MahjonggWin() {
        title = U"Mahjongg Solitaire";
        kind = "mahjongg";
        r = {-1, -1, 700, 500};
        minW = 480;
        minH = 360;
        mb.menus = {{U"~Game", {{U"~New game", 1, U"F2"}, {U"~Undo", 2, U"Backspace"}, {U"~Hint", 3, U"H"},
                                {U"~Shuffle what is left", 4}, {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}}};
        deal();
    }
    static int group(int face) { return face < 34 ? face : face < 38 ? 34 : 35; }  // flowers match flowers, seasons seasons
    void layout() {
        t.clear();
        auto row = [&](int z, int y, int x0, int x1) {
            for (int x = x0; x <= x1; x += 2) t.push_back(Tile{x, y, z, 0, false});
        };
        row(0, 0, 2, 24); row(0, 2, 6, 20); row(0, 4, 4, 22); row(0, 6, 2, 24);
        row(0, 8, 2, 24); row(0, 10, 4, 22); row(0, 12, 6, 20); row(0, 14, 2, 24);
        t.push_back(Tile{0, 7, 0, 0, false});
        t.push_back(Tile{26, 7, 0, 0, false});
        t.push_back(Tile{28, 7, 0, 0, false});
        for (int y = 2; y <= 12; y += 2) row(1, y, 8, 18);
        for (int y = 4; y <= 10; y += 2) row(2, y, 10, 16);
        for (int y = 6; y <= 8; y += 2) row(3, y, 12, 14);
        t.push_back(Tile{13, 7, 4, 0, false});
    }
    void assignFaces() {
        std::vector<int> faces;
        for (int f = 0; f < 34; ++f)
            for (int k = 0; k < 4; ++k) faces.push_back(f);
        for (int f = 34; f < 42; ++f) faces.push_back(f);
        std::shuffle(faces.begin(), faces.end(), rng());
        size_t k = 0;
        for (Tile& x : t)
            if (!x.gone) x.face = faces[k++];
    }
    void deal() {
        layout();
        assignFaces();
        undo.clear();
        sel = hintA = hintB = -1;
    }
    bool isFree(int i) const {
        const Tile& a = t[i];
        if (a.gone) return false;
        bool left = false, right = false;
        for (const Tile& o : t) {
            if (o.gone || &o == &a) continue;
            if (o.z == a.z + 1 && std::abs(o.x - a.x) < 2 && std::abs(o.y - a.y) < 2) return false;
            if (o.z == a.z && std::abs(o.y - a.y) < 2) {
                if (o.x == a.x - 2) left = true;
                if (o.x == a.x + 2) right = true;
            }
        }
        return !left || !right;
    }
    int left() const {
        int n = 0;
        for (const Tile& x : t) n += !x.gone;
        return n;
    }
    bool findPair(int& a, int& b) const {
        for (int i = 0; i < (int)t.size(); ++i)
            if (isFree(i))
                for (int j = i + 1; j < (int)t.size(); ++j)
                    if (isFree(j) && group(t[i].face) == group(t[j].face)) {
                        a = i;
                        b = j;
                        return true;
                    }
        return false;
    }
    void afterMove() {
        hintA = hintB = -1;
        int a, b;
        if (left() == 0) tell(U"Mahjongg Solitaire", U"The board is clear. Well done!");
        else if (!findPair(a, b)) tell(U"Mahjongg Solitaire", U"No more pairs can be taken.\n\nGame > Shuffle what is left mixes the remaining tiles;\nGame > Undo steps back.");
    }
    std::u32string frameTitle() const override { return title + U" - " + num(left()) + U" tiles"; }
    uint32_t clientColor() const override { return 0x205040; }

    void drawFace(Canvas& c, PmRect q, int face) {
        int fb = c.createFont(L"Tahoma", 11, true, false, false);
        int fhb = c.fontHeight(fb), fhs = c.fontHeight(PMF_SMALL);
        std::u32string big, small;
        uint32_t ink = kInk;
        if (face < 27) {  // three suits of nine
            static const char32_t* suitName[] = {U"dot", U"bam", U"chr"};
            static const uint32_t suitInk[] = {0x1040C0, 0x008030, 0xC01010};
            big = num(face % 9 + 1);
            small = suitName[face / 9];
            ink = suitInk[face / 9];
        } else if (face < 31) {
            static const char32_t* w[] = {U"E", U"S", U"W", U"N"};
            big = w[face - 27];
            small = U"wind";
        } else if (face < 34) {
            static const uint32_t di[] = {0xC01010, 0x008030, 0x1040C0};
            big = U"D";
            small = face == 31 ? U"red" : face == 32 ? U"grn" : U"wht";
            ink = di[face - 31];
        } else if (face < 38) {
            big = num(face - 33);
            small = U"flwr";
            ink = 0xB000A0;
        } else {
            big = num(face - 37);
            small = U"sea";
            ink = 0xB06000;
        }
        int ty = q.y + std::max(0, (q.h - fhb - fhs) / 2);
        c.textCentered(q.x, ty, q.w, big, fb, ink);
        if (q.h >= fhb + fhs) c.textCentered(q.x, ty + fhb - c.S(1), q.w, small, PMF_SMALL, ink);
    }
    void paint(Canvas& c, PmRect cl, bool) override {
        spots.clear();
        int pad = c.S(8);
        // 15 tiles across (30 half units) and 8 down (16), plus room for the raised layers
        int tw = (cl.w - 2 * pad - c.S(16)) / 15, th = (cl.h - 2 * pad - c.S(16)) / 8;  // less the raised layers' offset
        if (th > tw * 4 / 3) th = tw * 4 / 3;
        if (tw > th * 3 / 4) tw = th * 3 / 4;
        tw -= tw % 2;
        th -= th % 2;
        int lift = std::max(2, tw / 8);
        int ox = cl.x + (cl.w - 15 * tw) / 2 + 2 * lift, oy = cl.y + (cl.h - 8 * th) / 2 + 2 * lift;
        std::vector<int> order;
        for (int i = 0; i < (int)t.size(); ++i)
            if (!t[i].gone) order.push_back(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            if (t[a].z != t[b].z) return t[a].z < t[b].z;
            if (t[a].y != t[b].y) return t[a].y < t[b].y;
            return t[a].x > t[b].x;
        });
        c.clip(cl.x, cl.y, cl.w, cl.h);
        for (int i : order) {
            const Tile& a = t[i];
            PmRect q{ox + a.x * tw / 2 - a.z * lift, oy + a.y * th / 2 - a.z * lift, tw, th};
            bool fr = isFree(i);
            c.fill(q.x + lift, q.y + lift, q.w, q.h, 0x806040);  // the tile's thickness, down and to the right
            c.fill(q.x, q.y, q.w, q.h, i == sel ? 0xFFE880 : (i == hintA || i == hintB) ? 0xA0FFB0 : fr ? 0xFFFFF0 : 0xDDD8C8);
            c.frame(q.x, q.y, q.w, q.h, 0x403020);
            drawFace(c, PmRect{q.x + 1, q.y + 1, q.w - 2, q.h - 2}, a.face);
            spots.push_back({q, i});
        }
        c.unclip();
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN && ev != ME_DBL) return;
        int hit = -1;
        for (size_t i = spots.size(); i-- > 0;)
            if (spots[i].first.in(x, y)) {
                hit = spots[i].second;
                break;
            }
        if (hit < 0 || !isFree(hit)) {
            sel = -1;
            return;
        }
        if (sel >= 0 && sel != hit && group(t[sel].face) == group(t[hit].face)) {
            t[sel].gone = t[hit].gone = true;
            undo.push_back({sel, hit});
            sel = -1;
            afterMove();
            return;
        }
        sel = sel == hit ? -1 : hit;
    }
    bool key(const Key& k) override {
        if (k.vk == kF2) command(1);
        else if (k.vk == kBack) command(2);
        else if (k.vk == 'H') command(3);
        else if (k.vk == kF3) command(9);
        else return false;
        return true;
    }
    void command(int id) override {
        if (id == 1) deal();
        if (id == 2 && !undo.empty()) {
            t[undo.back().first].gone = t[undo.back().second].gone = false;
            undo.pop_back();
            sel = hintA = hintB = -1;
        }
        if (id == 3 && !findPair(hintA, hintB)) hintA = hintB = -1;
        if (id == 4) {
            assignFaces();
            sel = hintA = hintB = -1;
        }
        if (id == 9) wantClose = true;
    }
};

// ================================================================ OS/2 Chess
// The board is 64 squares, a8 first. Pieces: PNBRQK white, pnbrqk black, '.' empty.
const char* const kPiece[6][12] = {
    {"............", "............", ".....##.....", "....####....", "....####....", ".....##.....", "....####....", ".....##.....",
     "....####....", "...######...", "..########..", "..########.."},                                                       // pawn
    {"............", "....##.#....", "...######...", "..#######...", ".###.####...", ".##..####...", "....#####...", "...#####....",
     "...#####....", "..#######...", ".#########..", ".#########.."},                                                       // knight
    {".....##.....", "....####....", "...##.###...", "...#.####...", "...######...", "....####....", ".....##.....", "....####....",
     "....####....", "...######...", ".##########.", ".##########."},                                                       // bishop
    {"............", ".##.####.##.", ".##########.", ".##########.", "..########..", "...######...", "...######...", "...######...",
     "...######...", "..########..", ".##########.", ".##########."},                                                       // rook
    {".#...##...#.", ".#.#.##.#.#.", "##.#.##.#.##", "##.######.##", ".##########.", ".##########.", "..########..", "...######...",
     "...######...", "..########..", ".##########.", ".##########."},                                                       // queen
    {".....##.....", "...######...", ".....##.....", "..##.##.##..", ".####..####.", ".##########.", ".##########.", "..########..",
     "...######...", "..########..", ".##########.", ".##########."},                                                       // king
};
struct ChessPos {
    char b[64];
    bool white = true;          // to move
    bool castle[4] = {true, true, true, true};  // white king side, white queen side, black king side, black queen side
    int ep = -1;                // the square a pawn just passed over
};
struct ChessMove {
    int from = 0, to = 0;
    char promo = 0;
};
bool isWhite(char p) { return p >= 'A' && p <= 'Z'; }
bool isBlack(char p) { return p >= 'a' && p <= 'z'; }
int pieceIndex(char p) {
    switch (p | 0x20) {
        case 'p': return 0;
        case 'n': return 1;
        case 'b': return 2;
        case 'r': return 3;
        case 'q': return 4;
        default: return 5;
    }
}
bool attacked(const ChessPos& p, int sq, bool byWhite) {
    int x = sq % 8, y = sq / 8;
    auto at = [&](int xx, int yy) -> char { return (xx < 0 || xx > 7 || yy < 0 || yy > 7) ? 0 : p.b[yy * 8 + xx]; };
    char P = byWhite ? 'P' : 'p', N = byWhite ? 'N' : 'n', B = byWhite ? 'B' : 'b', R = byWhite ? 'R' : 'r', Q = byWhite ? 'Q' : 'q',
         K = byWhite ? 'K' : 'k';
    int pd = byWhite ? 1 : -1;  // white pawns sit one row below the square they attack
    if (at(x - 1, y + pd) == P || at(x + 1, y + pd) == P) return true;
    static const int kn[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
    for (auto& d : kn)
        if (at(x + d[0], y + d[1]) == N) return true;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            if (!dx && !dy) continue;
            if (at(x + dx, y + dy) == K) return true;
            for (int k = 1; k < 8; ++k) {
                char c = at(x + dx * k, y + dy * k);
                if (!c) break;
                if (c == '.') continue;
                if (c == Q || (c == R && (!dx || !dy)) || (c == B && dx && dy)) return true;
                break;
            }
        }
    return false;
}
void applyMove(ChessPos& p, const ChessMove& m) {
    char pc = p.b[m.from];
    bool w = isWhite(pc);
    if ((pc | 0x20) == 'p' && m.to == p.ep) p.b[m.to + (w ? 8 : -8)] = '.';  // en passant takes the pawn beside
    p.ep = -1;
    if ((pc | 0x20) == 'p' && std::abs(m.to - m.from) == 16) p.ep = (m.from + m.to) / 2;
    if ((pc | 0x20) == 'k') {
        if (m.to - m.from == 2) {  // castling moves the rook too
            p.b[m.from + 1] = p.b[m.from + 3];
            p.b[m.from + 3] = '.';
        } else if (m.from - m.to == 2) {
            p.b[m.from - 1] = p.b[m.from - 4];
            p.b[m.from - 4] = '.';
        }
        p.castle[w ? 0 : 2] = p.castle[w ? 1 : 3] = false;
    }
    auto rook = [&](int sq) {
        if (sq == 63) p.castle[0] = false;
        if (sq == 56) p.castle[1] = false;
        if (sq == 7) p.castle[2] = false;
        if (sq == 0) p.castle[3] = false;
    };
    rook(m.from);
    rook(m.to);
    p.b[m.to] = m.promo ? m.promo : pc;
    p.b[m.from] = '.';
    p.white = !p.white;
}
int kingSquare(const ChessPos& p, bool white) {
    for (int i = 0; i < 64; ++i)
        if (p.b[i] == (white ? 'K' : 'k')) return i;
    return -1;
}
void genMoves(const ChessPos& p, std::vector<ChessMove>& out, bool legalOnly = true) {
    std::vector<ChessMove> v;
    bool w = p.white;
    auto mine = [&](char c) { return w ? isWhite(c) : isBlack(c); };
    auto theirs = [&](char c) { return w ? isBlack(c) : isWhite(c); };
    for (int sq = 0; sq < 64; ++sq) {
        char pc = p.b[sq];
        if (!mine(pc)) continue;
        int x = sq % 8, y = sq / 8;
        auto add = [&](int xx, int yy) {  // true: the square was empty (a slider goes on)
            if (xx < 0 || xx > 7 || yy < 0 || yy > 7) return false;
            char c = p.b[yy * 8 + xx];
            if (mine(c)) return false;
            v.push_back(ChessMove{sq, yy * 8 + xx, 0});
            return c == '.';
        };
        switch (pc | 0x20) {
            case 'p': {
                int d = w ? -1 : 1, start = w ? 6 : 1, last = w ? 0 : 7;
                auto push = [&](int to) {
                    if (to / 8 == last) v.push_back(ChessMove{sq, to, w ? 'Q' : 'q'});
                    else v.push_back(ChessMove{sq, to, 0});
                };
                if (y + d >= 0 && y + d <= 7 && p.b[(y + d) * 8 + x] == '.') {
                    push((y + d) * 8 + x);
                    if (y == start && p.b[(y + 2 * d) * 8 + x] == '.') v.push_back(ChessMove{sq, (y + 2 * d) * 8 + x, 0});
                }
                for (int dx : {-1, 1}) {
                    int xx = x + dx, yy = y + d;
                    if (xx < 0 || xx > 7 || yy < 0 || yy > 7) continue;
                    int to = yy * 8 + xx;
                    if (theirs(p.b[to]) || to == p.ep) push(to);
                }
                break;
            }
            case 'n': {
                static const int kn[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
                for (auto& d : kn) add(x + d[0], y + d[1]);
                break;
            }
            case 'k': {
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (dx || dy) add(x + dx, y + dy);
                int home = w ? 60 : 4;
                if (sq == home && !attacked(p, sq, !w)) {
                    if (p.castle[w ? 0 : 2] && p.b[sq + 1] == '.' && p.b[sq + 2] == '.' && p.b[sq + 3] == (w ? 'R' : 'r') &&
                        !attacked(p, sq + 1, !w))
                        v.push_back(ChessMove{sq, sq + 2, 0});
                    if (p.castle[w ? 1 : 3] && p.b[sq - 1] == '.' && p.b[sq - 2] == '.' && p.b[sq - 3] == '.' &&
                        p.b[sq - 4] == (w ? 'R' : 'r') && !attacked(p, sq - 1, !w))
                        v.push_back(ChessMove{sq, sq - 2, 0});
                }
                break;
            }
            default: {
                bool diag = (pc | 0x20) != 'r', straight = (pc | 0x20) != 'b';
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (!dx && !dy) continue;
                        if ((dx && dy) ? !diag : !straight) continue;
                        for (int k = 1; k < 8 && add(x + dx * k, y + dy * k); ++k) {}
                    }
            }
        }
    }
    for (const ChessMove& m : v) {
        if (legalOnly) {
            ChessPos n = p;
            applyMove(n, m);
            int ks = kingSquare(n, w);
            if (ks < 0 || attacked(n, ks, !w)) continue;
        }
        out.push_back(m);
    }
}
int pieceValue(char c) {
    switch (c | 0x20) {
        case 'p': return 100;
        case 'n': return 320;
        case 'b': return 330;
        case 'r': return 500;
        case 'q': return 900;
        case 'k': return 20000;
    }
    return 0;
}
int evaluate(const ChessPos& p) {  // for the side to move
    int s = 0;
    for (int i = 0; i < 64; ++i) {
        char c = p.b[i];
        if (c == '.') continue;
        int x = i % 8, y = i / 8, v = pieceValue(c);
        int centre = 6 - (std::abs(2 * x - 7) + std::abs(2 * y - 7)) / 2;  // 0 at the rim .. 6 in the middle
        switch (c | 0x20) {
            case 'p': v += (isWhite(c) ? 6 - y : y - 1) * 8 + (x >= 2 && x <= 5 ? centre * 3 : 0); break;
            case 'n': case 'b': v += centre * 6; break;
            case 'q': v += centre * 2; break;
            case 'k': v -= centre * 6; break;   // stay home until the end
            default: break;
        }
        s += isWhite(c) ? v : -v;
    }
    return p.white ? s : -s;
}
int searchChess(const ChessPos& p, int depth, int alpha, int beta, ChessMove* best, long& nodes) {
    ++nodes;
    std::vector<ChessMove> ms;
    genMoves(p, ms);
    if (ms.empty()) {
        int ks = kingSquare(p, p.white);
        return ks >= 0 && attacked(p, ks, !p.white) ? -30000 - depth : 0;  // mate (sooner is worse) or stalemate
    }
    if (depth <= 0) {
        // at the horizon only captures are followed, so a piece is not left hanging
        int stand = evaluate(p);
        if (depth < -3 || stand >= beta) return stand;
        alpha = std::max(alpha, stand);
        for (const ChessMove& m : ms) {
            if (p.b[m.to] == '.' && !m.promo) continue;
            ChessPos n = p;
            applyMove(n, m);
            int v = -searchChess(n, depth - 1, -beta, -alpha, nullptr, nodes);
            if (v > alpha) alpha = v;
            if (alpha >= beta) break;
        }
        return alpha;
    }
    std::stable_sort(ms.begin(), ms.end(), [&](const ChessMove& a, const ChessMove& b) {
        return pieceValue(p.b[a.to]) - pieceValue(p.b[a.from]) / 16 > pieceValue(p.b[b.to]) - pieceValue(p.b[b.from]) / 16;
    });
    for (const ChessMove& m : ms) {
        ChessPos n = p;
        applyMove(n, m);
        int v = -searchChess(n, depth - 1, -beta, -alpha, nullptr, nodes);
        if (v > alpha) {
            alpha = v;
            if (best) *best = m;
        }
        if (alpha >= beta) break;
    }
    return alpha;
}

struct ChessWin : GameWin {
    ChessPos pos;
    std::vector<ChessPos> history;
    int sel = -1, lastFrom = -1, lastTo = -1, level = 2, ticks = 0;
    bool humanWhite = true, over = false;
    std::u32string status;
    PmRect board;

    ChessWin() {
        title = U"OS/2 Chess";
        kind = "chess";
        r = {-1, -1, 470, 520};
        minW = 300;
        minH = 340;
        mb.menus = {{U"~Game", {{U"~New game", 1, U"F2"}, {U"~Take back", 2, U"Backspace"}, {U"~Switch sides", 3},
                                {U"", 0, U"", true}, {U"E~xit", 9, U"F3"}}},
                    {U"~Level", {{U"~Beginner", 11}, {U"~Intermediate", 12}, {U"~Advanced", 13}}}};
        mb.onOpen = [this](int m) {
            if (m == 1)
                for (int i = 0; i < 3; ++i) mb.menus[1].items[i].checked = level == i + 1;
        };
        reset();
    }
    void reset() {
        static const char* start = "rnbqkbnrpppppppp................................PPPPPPPPRNBQKBNR";
        pos = ChessPos();
        std::copy(start, start + 64, pos.b);
        history.clear();
        sel = lastFrom = lastTo = -1;
        over = false;
        humanWhite = true;
        note();
    }
    bool humansTurn() const { return pos.white == humanWhite; }
    void note() {
        std::vector<ChessMove> ms;
        genMoves(pos, ms);
        int ks = kingSquare(pos, pos.white);
        bool check = ks >= 0 && attacked(pos, ks, !pos.white);
        if (ms.empty()) {
            over = true;
            status = check ? (pos.white ? U"Checkmate. Black wins." : U"Checkmate. White wins.") : U"Stalemate: a draw.";
        } else {
            status = std::u32string(pos.white ? U"White" : U"Black") + (humansTurn() ? U" to move (you)" : U" to move (computer)") +
                     (check ? U" - check!" : U"");
        }
    }
    void make(const ChessMove& m) {
        history.push_back(pos);
        applyMove(pos, m);
        lastFrom = m.from;
        lastTo = m.to;
        sel = -1;
        ticks = 0;
        note();
    }
    void tick() override {
        if (over || humansTurn() || dlg) return;
        if (++ticks < 2) return;
        ChessMove best;
        long nodes = 0;
        searchChess(pos, level + 1, -1000000, 1000000, &best, nodes);
        make(best);
        if (over) tell(U"OS/2 Chess", status);
    }
    std::u32string frameTitle() const override { return title; }
    uint32_t clientColor() const override { return PM_PALEGRAY; }
    int squareAt(int col, int row) const { return humanWhite ? row * 8 + col : (7 - row) * 8 + (7 - col); }
    void paint(Canvas& c, PmRect cl, bool) override {
        int pad = c.S(18), fh = c.fontHeight(PMF_SYSTEM);
        int side = std::min(cl.w - 2 * pad, cl.h - 2 * pad - fh);
        side -= side % 8;
        board = {cl.x + (cl.w - side) / 2, cl.y + pad, side, side};
        int q = side / 8;
        c.frame(board.x - 2, board.y - 2, side + 4, side + 4, kInk, 2);
        std::vector<ChessMove> ms;
        if (sel >= 0) genMoves(pos, ms);
        for (int row = 0; row < 8; ++row)
            for (int col = 0; col < 8; ++col) {
                int sq = squareAt(col, row), x = board.x + col * q, y = board.y + row * q;
                bool light = (row + col) % 2 == 0;
                uint32_t bg = light ? 0xE8DCC0 : 0x7A9A6A;
                if (sq == lastFrom || sq == lastTo) bg = light ? 0xF0E890 : 0xB8B850;
                if (sq == sel) bg = 0xF0C040;
                c.fill(x, y, q, q, bg);
                for (const ChessMove& m : ms)
                    if (m.from == sel && m.to == sq) c.fill(x + q / 2 - q / 10, y + q / 2 - q / 10, q / 5, q / 5, 0x406040);
                char pc = pos.b[sq];
                if (pc != '.') {
                    int m = std::max(2, q / 10), d = q - 2 * m, o = std::max(1, d / 24);
                    uint32_t body = isWhite(pc) ? 0xFFFFFF : 0x202020, edge = isWhite(pc) ? 0x202020 : 0xA0A0A0;
                    const char* const* bits = kPiece[pieceIndex(pc)];
                    for (int oy = -o; oy <= o; oy += o)
                        for (int ox = -o; ox <= o; ox += o)
                            if (ox || oy) drawBits(c, bits, 12, x + m + ox, y + m + oy, d, d, edge);
                    drawBits(c, bits, 12, x + m, y + m, d, d, body);
                }
            }
        for (int i = 0; i < 8; ++i) {  // the board's letters and numbers
            char32_t file = (char32_t)(humanWhite ? U'a' + i : U'h' - i), rank = (char32_t)(humanWhite ? U'8' - i : U'1' + i);
            c.textCentered(board.x + i * q, board.y + side + c.S(2), q, std::u32string(1, file), PMF_SMALL, kInk);
            c.text(board.x - c.S(12), board.y + i * q + (q - c.fontHeight(PMF_SMALL)) / 2, std::u32string(1, rank), PMF_SMALL, kInk);
        }
        c.text(board.x, cl.y + cl.h - fh - c.S(2), status, PMF_SYSTEM, kInk);
    }
    void mouse(int x, int y, MouseEv ev) override {
        if (ev != ME_DOWN || over || !humansTurn() || !board.in(x, y)) return;
        int q = board.w / 8, sq = squareAt((x - board.x) / q, (y - board.y) / q);
        if (sel >= 0) {
            std::vector<ChessMove> ms;
            genMoves(pos, ms);
            for (const ChessMove& m : ms)
                if (m.from == sel && m.to == sq) {
                    make(m);
                    if (over) tell(U"OS/2 Chess", status);
                    return;
                }
        }
        char pc = pos.b[sq];
        sel = (pc != '.' && isWhite(pc) == pos.white) ? sq : -1;
    }
    bool key(const Key& k) override {
        if (k.vk == kF2) command(1);
        else if (k.vk == kBack) command(2);
        else if (k.vk == kF3) command(9);
        else if (k.vk == kEsc && sel >= 0) sel = -1;
        else return false;
        return true;
    }
    void command(int id) override {
        if (id == 1) reset();
        if (id == 2) {  // back to the player's previous turn
            while (!history.empty()) {
                pos = history.back();
                history.pop_back();
                if (humansTurn()) break;
            }
            sel = lastFrom = lastTo = -1;
            over = false;
            note();
        }
        if (id == 3) {
            humanWhite = !humanWhite;
            sel = -1;
            ticks = 0;
            note();
        }
        if (id >= 11 && id <= 13) level = id - 10;
        if (id == 9) wantClose = true;
    }
};

}  // namespace

std::unique_ptr<PmWin> makeOs2Game(const std::string& kind) {
    if (kind == "klondike") return std::make_unique<KlondikeWin>();
    if (kind == "reversi") return std::make_unique<ReversiWin>();
    if (kind == "scramble") return std::make_unique<ScrambleWin>();
    if (kind == "mahjongg") return std::make_unique<MahjonggWin>();
    if (kind == "chess") return std::make_unique<ChessWin>();
    return nullptr;
}
