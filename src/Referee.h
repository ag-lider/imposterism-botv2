// Referee: the server's own copy of the board rules, so nobody can fake a result.
#ifndef REFEREE_H
#define REFEREE_H

#include <string>
#include <vector>

namespace ref {

struct Move {
    int from = -1, to = -1;
    std::vector<int> path, taken;
    char promo = 0;
};

struct State {
    std::string game, b, castle;   // b: one char per square, '.' = empty
    int w = 8, h = 8, t = 0, ep = -1, quiet = 0;
    std::vector<std::string> seen;   // earlier positions (chess repetition)
};

State start(const std::string& game);
std::vector<Move> moves(const State& s);
// plays the move if it is legal
bool play(State& s, const Move& m);
// -2 still playing, -1 draw, 0 or 1 = that player won
int result(const State& s);

}  // namespace ref
#endif
