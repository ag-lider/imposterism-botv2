#include "Referee.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace ref {
namespace {

bool inside(int r, int c) { return r >= 0 && r < 8 && c >= 0 && c < 8; }
bool own(char p, int t) { return p != '.' && (std::isupper(static_cast<unsigned char>(p)) != 0) == (t == 0); }
char low(char p) { return static_cast<char>(std::tolower(static_cast<unsigned char>(p))); }

const int KNIGHT[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
const int ALL[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

// ---------------------------------------------------------------- chess
bool attacked(const std::string& b, int sq, int by) {
    int r = sq / 8, c = sq % 8;
    auto is = [&](int rr, int cc, char ch) {
        return inside(rr, cc) && b[rr * 8 + cc] == (by ? ch : static_cast<char>(std::toupper(ch)));
    };
    int pr = by == 0 ? r + 1 : r - 1;
    if (is(pr, c - 1, 'p') || is(pr, c + 1, 'p')) {
        return true;
    }
    for (auto& k : KNIGHT) {
        if (is(r + k[0], c + k[1], 'n')) {
            return true;
        }
    }
    for (auto& d : ALL) {
        if (is(r + d[0], c + d[1], 'k')) {
            return true;
        }
        for (int rr = r + d[0], cc = c + d[1]; inside(rr, cc); rr += d[0], cc += d[1]) {
            if (b[rr * 8 + cc] == '.') {
                continue;
            }
            if (is(rr, cc, 'q') || is(rr, cc, d[0] && d[1] ? 'b' : 'r')) {
                return true;
            }
            break;
        }
    }
    return false;
}

bool inCheck(const std::string& b, int t) {
    size_t k = b.find(t ? 'k' : 'K');
    return k != std::string::npos && attacked(b, static_cast<int>(k), 1 - t);
}

State apply(const State& s, const Move& m) {
    State n = s;
    n.t = 1 - s.t;
    std::string& b = n.b;
    if (s.game == "c4" || s.game == "ttt") {
        b[m.to] = s.t ? 'y' : 'x';
        return n;
    }
    char p = b[m.from];
    if (s.game == "checkers") {
        bool man = p == low(p);
        b[m.from] = '.';
        for (int x : m.taken) {
            b[x] = '.';
        }
        bool crowned = m.to / 8 == (low(p) == 'r' ? 0 : 7);
        if ((s.rules & BACK_CAPTURE) && !(s.rules & MOST_CAPTURE)) {
            for (size_t i = 1; i < m.path.size(); ++i) {
                crowned = crowned || m.path[i] / 8 == (low(p) == 'r' ? 0 : 7);
            }
        }
        if (man && crowned) {
            p = static_cast<char>(std::toupper(p));
        }
        b[m.to] = p;
        n.quiet = !m.taken.empty() || man ? 0 : s.quiet + 1;
        return n;
    }
    bool pawn = low(p) == 'p', capture = b[m.to] != '.';
    if (pawn && m.to == s.ep) {
        b[m.to + (s.t ? -8 : 8)] = '.';
    }
    if (low(p) == 'k' && std::abs(m.to - m.from) == 2) {
        int rf = m.to > m.from ? m.from + 3 : m.from - 4, rt = m.to > m.from ? m.from + 1 : m.from - 1;
        b[rt] = b[rf];
        b[rf] = '.';
    }
    if (pawn && (m.to < 8 || m.to > 55)) {
        char q = m.promo ? m.promo : 'q';
        p = s.t ? q : static_cast<char>(std::toupper(q));
    }
    b[m.to] = p;
    b[m.from] = '.';
    for (const auto& x : {std::pair<int, const char*>{60, "KQ"}, {4, "kq"}, {63, "K"}, {56, "Q"}, {7, "k"}, {0, "q"}}) {
        if (m.from == x.first || m.to == x.first) {
            for (const char* f = x.second; *f; ++f) {
                size_t at = n.castle.find(*f);
                if (at != std::string::npos) {
                    n.castle.erase(at, 1);
                }
            }
        }
    }
    n.ep = pawn && std::abs(m.to - m.from) == 16 ? (m.to + m.from) / 2 : -1;
    n.quiet = pawn || capture ? 0 : s.quiet + 1;
    return n;
}

void chessMoves(const State& s, std::vector<Move>& out) {
    std::vector<Move> all;
    const std::string& b = s.b;
    int t = s.t;
    auto push = [&](int from, int to) {
        Move m;
        m.from = from;
        m.to = to;
        all.push_back(m);
    };
    for (int i = 0; i < 64; ++i) {
        char p = b[i];
        if (!own(p, t)) {
            continue;
        }
        int r = i / 8, c = i % 8;
        char k = low(p);
        auto add = [&](int rr, int cc) {
            if (!inside(rr, cc) || own(b[rr * 8 + cc], t)) {
                return false;
            }
            push(i, rr * 8 + cc);
            return b[rr * 8 + cc] == '.';
        };
        if (k == 'p') {
            int d = t ? 1 : -1;
            if (inside(r + d, c) && b[i + 8 * d] == '.') {
                push(i, i + 8 * d);
                if (r == (t ? 1 : 6) && b[i + 16 * d] == '.') {
                    push(i, i + 16 * d);
                }
            }
            for (int x : {-1, 1}) {
                if (inside(r + d, c + x)) {
                    int j = i + 8 * d + x;
                    if (own(b[j], 1 - t) || j == s.ep) {
                        push(i, j);
                    }
                }
            }
        } else if (k == 'n') {
            for (auto& j : KNIGHT) {
                add(r + j[0], c + j[1]);
            }
        } else {
            for (auto& d : ALL) {
                bool diagonal = d[0] && d[1];
                if ((k == 'r' && diagonal) || (k == 'b' && !diagonal)) {
                    continue;
                }
                for (int n = 1; n < (k == 'k' ? 2 : 8); ++n) {
                    if (!add(r + d[0] * n, c + d[1] * n)) {
                        break;
                    }
                }
            }
            if (k == 'k' && i == (t ? 4 : 60) && !attacked(b, i, 1 - t)) {
                char rook = t ? 'r' : 'R';
                if (s.castle.find(t ? 'k' : 'K') != std::string::npos && b[i + 3] == rook && b[i + 1] == '.' &&
                    b[i + 2] == '.' && !attacked(b, i + 1, 1 - t)) {
                    push(i, i + 2);
                }
                if (s.castle.find(t ? 'q' : 'Q') != std::string::npos && b[i - 4] == rook && b[i - 1] == '.' &&
                    b[i - 2] == '.' && b[i - 3] == '.' && !attacked(b, i - 1, 1 - t)) {
                    push(i, i - 2);
                }
            }
        }
    }
    for (const Move& m : all) {
        if (!inCheck(apply(s, m).b, t)) {
            out.push_back(m);
        }
    }
}

// ---------------------------------------------------------------- checkers
const int DIAG[4][2] = {{-1, -1}, {-1, 1}, {1, -1}, {1, 1}};

bool forward(char p, int dr) { return low(p) == 'r' ? dr < 0 : dr > 0; }

// b has the moving piece already lifted off the board
void jumps(const State& s, const std::string& b, int i, char p, std::vector<int> path, std::vector<int> taken,
           std::vector<Move>& out) {
    bool more = false, king = p != low(p), flying = king && (s.rules & FLYING_KING);
    for (auto& d : DIAG) {
        if (!king && !(s.rules & BACK_CAPTURE) && !forward(p, d[0])) {
            continue;
        }
        int r = i / 8 + d[0], c = i % 8 + d[1];
        while (flying && inside(r, c) && b[r * 8 + c] == '.') {
            r += d[0];
            c += d[1];
        }
        if (!inside(r, c)) {
            continue;
        }
        int m = r * 8 + c;
        if (b[m] == '.' || low(b[m]) == low(p) || std::find(taken.begin(), taken.end(), m) != taken.end()) {
            continue;
        }
        for (int R = r + d[0], C = c + d[1]; inside(R, C) && b[R * 8 + C] == '.'; R += d[0], C += d[1]) {
            int to = R * 8 + C;
            more = true;
            auto path2 = path;
            auto taken2 = taken;
            path2.push_back(to);
            taken2.push_back(m);
            bool crown = !king && R == (p == 'r' ? 0 : 7);
            if (crown && !(s.rules & BACK_CAPTURE)) {
                out.push_back({path[0], to, path2, taken2, 0});   // crowning ends the move
            } else {
                char next = crown && !(s.rules & MOST_CAPTURE) ? static_cast<char>(std::toupper(p)) : p;
                jumps(s, b, to, next, path2, taken2, out);
            }
            if (!flying) {
                break;
            }
        }
    }
    if (!more && !taken.empty()) {
        out.push_back({path[0], i, path, taken, 0});
    }
}

void checkersMoves(const State& s, std::vector<Move>& out) {
    std::vector<Move> caps, steps;
    for (int i = 0; i < 64; ++i) {
        char p = s.b[i];
        if (p == '.' || low(p) != (s.t ? 'b' : 'r')) {
            continue;
        }
        std::string lifted = s.b;
        lifted[i] = '.';
        jumps(s, lifted, i, p, {i}, {}, caps);
        bool king = p != low(p);
        for (auto& d : DIAG) {
            if (!king && !(s.rules & BACK_MOVE) && !forward(p, d[0])) {
                continue;
            }
            for (int r = i / 8 + d[0], c = i % 8 + d[1]; inside(r, c) && s.b[r * 8 + c] == '.'; r += d[0], c += d[1]) {
                steps.push_back({i, r * 8 + c, {}, {}, 0});
                if (!king || !(s.rules & FLYING_KING)) {
                    break;
                }
            }
        }
    }
    if ((s.rules & MOST_CAPTURE) && !caps.empty()) {
        size_t most = 0;
        for (const Move& m : caps) {
            most = std::max(most, m.taken.size());
        }
        caps.erase(std::remove_if(caps.begin(), caps.end(), [&](const Move& m) { return m.taken.size() < most; }), caps.end());
    }
    out = caps;
    if (caps.empty() || !(s.rules & FORCED)) {
        out.insert(out.end(), steps.begin(), steps.end());
    }
}

bool line(const State& s, int need) {
    const int D[4][2] = {{0, 1}, {1, 0}, {1, 1}, {1, -1}};
    for (int r = 0; r < s.h; ++r) {
        for (int c = 0; c < s.w; ++c) {
            char p = s.b[r * s.w + c];
            if (p == '.') {
                continue;
            }
            for (auto& d : D) {
                int n = 1;
                while (n < need) {
                    int R = r + d[0] * n, C = c + d[1] * n;
                    if (R < 0 || R >= s.h || C < 0 || C >= s.w || s.b[R * s.w + C] != p) {
                        break;
                    }
                    ++n;
                }
                if (n == need) {
                    return true;
                }
            }
        }
    }
    return false;
}

std::string key(const State& s) { return s.b + std::to_string(s.t) + s.castle + std::to_string(s.ep); }

}  // namespace

State start(const std::string& game, int rules) {
    State s;
    s.game = game;
    s.rules = rules;
    if (game == "c4") {
        s.w = 7;
        s.h = 6;
    } else if (game == "ttt") {
        s.w = s.h = 3;
    }
    s.b.assign(static_cast<size_t>(s.w * s.h), '.');
    if (game == "chess") {
        s.b.replace(0, 8, "rnbqkbnr");
        s.b.replace(8, 8, "pppppppp");
        s.b.replace(48, 8, "PPPPPPPP");
        s.b.replace(56, 8, "RNBQKBNR");
        s.castle = "KQkq";
        s.seen.push_back(key(s));
    } else if (game == "checkers") {
        for (int i = 0; i < 64; ++i) {
            if ((i / 8 + i) & 1) {
                s.b[i] = i < 24 ? 'b' : i > 39 ? 'r' : '.';
            }
        }
    }
    return s;
}

std::vector<Move> moves(const State& s) {
    std::vector<Move> out;
    if (s.game == "chess") {
        chessMoves(s, out);
    } else if (s.game == "checkers") {
        checkersMoves(s, out);
    } else if (s.game == "ttt") {
        for (int i = 0; i < 9; ++i) {
            if (s.b[i] == '.') {
                out.push_back({-1, i, {}, {}, 0});
            }
        }
    } else {
        for (int c = 0; c < s.w; ++c) {
            for (int r = s.h - 1; r >= 0; --r) {
                if (s.b[r * s.w + c] == '.') {
                    out.push_back({-1, r * s.w + c, {}, {}, 0});
                    break;
                }
            }
        }
    }
    return out;
}

bool play(State& s, const Move& m) {
    for (Move legal : moves(s)) {
        if (legal.from != m.from || legal.to != m.to || legal.path != m.path) {
            continue;
        }
        if (m.promo) {
            if (std::string("qrbn").find(m.promo) == std::string::npos) {
                return false;
            }
            legal.promo = m.promo;
        }
        s = apply(s, legal);
        if (s.game == "chess") {
            s.seen.push_back(key(s));
        }
        return true;
    }
    return false;
}

int result(const State& s) {
    if (s.game == "c4" || s.game == "ttt") {
        if (line(s, s.game == "c4" ? 4 : 3)) {
            return 1 - s.t;
        }
        return s.b.find('.') == std::string::npos ? -1 : -2;
    }
    if (moves(s).empty()) {
        if (s.game == "checkers") {
            return (s.rules & GIVEAWAY) ? s.t : 1 - s.t;
        }
        return inCheck(s.b, s.t) ? 1 - s.t : -1;
    }
    if (s.game == "checkers") {
        return s.quiet >= 80 ? -1 : -2;
    }
    int pieces = 0;
    bool minorOnly = true;
    for (char p : s.b) {
        if (p != '.') {
            ++pieces;
            minorOnly = minorOnly && std::string("kbn").find(low(p)) != std::string::npos;
        }
    }
    if (s.quiet >= 100 || (minorOnly && pieces < 4) || std::count(s.seen.begin(), s.seen.end(), key(s)) >= 3) {
        return -1;
    }
    return -2;
}

}  // namespace ref
