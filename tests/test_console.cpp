#include <iostream>
#include <cassert>
#include <string>
#include "GameEngine.h"

// Walks one full round: every living player gives a clue, then the group
// opens the poll and everybody chooses "vote now".
static void playClueAndDecision(GameEngine& e, bool everyoneVotesNow) {
    while (e.getPhase() == Phase::CLUES) {
        int64_t id = e.getCurrentSpeakerId();
        assert(id != 0);
        ClueResult c = e.submitClue(id, "hint");
        assert(c.accepted);
        if (c.roundComplete) {
            break;
        }
    }
    e.startDiscussion();
    assert(e.getPhase() == Phase::DISCUSSION);
    e.startDecision();
    assert(e.getPhase() == Phase::DECISION);
    (void)everyoneVotesNow;
}

void runAutomatedTests() {
    GameEngine engine;

    // --- lobby ---
    assert(engine.loadCategory("invalid_category") == false);
    assert(engine.loadCategory("../etc/passwd") == false);
    assert(engine.loadCategory("food") == true);
    assert(engine.startMatch() == false);

    assert(engine.addPlayer(101, "Ali") == true);
    assert(engine.addPlayer(101, "Ali") == false);
    assert(engine.addPlayer(102, "Vali") == true);
    assert(engine.startMatch() == false);
    assert(engine.addPlayer(103, "Hasan") == true);
    assert(engine.addPlayer(104, "Husan") == true);
    assert(engine.startMatch() == true);
    assert(engine.getPhase() == Phase::CLUES);
    assert(engine.getRound() == 1);
    assert(engine.addPlayer(105, "Late") == false);   // lobby closed

    auto assignments = engine.getPlayerAssignments();
    assert(assignments.size() == 4);

    // --- clue turns ---
    int64_t first = engine.getCurrentSpeakerId();
    assert(first != 0);
    int64_t other = (first == 101) ? 102 : 101;
    ClueResult wrongTurn = engine.submitClue(other, "banana");
    assert(!wrongTurn.accepted && wrongTurn.message.empty());   // ignored silently
    assert(!engine.submitClue(first, "one two three four").accepted);
    assert(!engine.submitClue(first, "   ").accepted);
    assert(engine.getCurrentSpeakerId() == first);              // still their turn

    assert(engine.submitClue(first, "tasty").accepted);
    assert(engine.getCurrentSpeakerId() != first);
    ClueResult skipped = engine.skipCurrentSpeaker();
    assert(skipped.accepted && !skipped.roundComplete);
    assert(engine.submitClue(engine.getCurrentSpeakerId(), "yum").accepted);
    ClueResult last = engine.submitClue(engine.getCurrentSpeakerId(), "food");
    assert(last.accepted && last.roundComplete);
    assert(engine.getCurrentSpeakerId() == 0);

    // --- discussion + poll ---
    assert(engine.castDecision(101, true).accepted == false);    // poll not open yet
    engine.startDiscussion();
    engine.startDecision();
    assert(engine.castDecision(999, true).accepted == false);    // not in the match
    assert(engine.castDecision(101, false).accepted);
    assert(engine.castDecision(102, false).accepted);
    assert(engine.castDecision(103, true).accepted);
    DecisionResult d = engine.castDecision(104, false);          // 1 yes vs 3 no -> next round
    assert(d.resolved && !d.goToVote);
    assert(engine.getRound() == 2);
    assert(engine.getPhase() == Phase::CLUES);

    // --- poll that goes to voting ---
    playClueAndDecision(engine, true);
    assert(engine.castDecision(101, true).accepted);
    assert(engine.castDecision(102, true).accepted);
    assert(engine.castDecision(103, true).accepted);
    d = engine.castDecision(104, true);
    assert(d.resolved && d.goToVote);
    assert(engine.getPhase() == Phase::VOTING);

    // --- voting ---
    assert(engine.getVoteOptions().size() == 4);
    VoteResult selfVote = engine.castVote(101, 1);
    assert(selfVote.roundEnded == false && !selfVote.accepted);
    VoteResult invalidVote = engine.castVote(101, 99);
    assert(invalidVote.roundEnded == false && !invalidVote.accepted);
    VoteResult outsider = engine.castVote(555, 1);
    assert(!outsider.accepted);

    // 101->2, 102->1, 103->1, 104->1  => player #1 (Ali) is eliminated
    assert(engine.castVote(101, 2).accepted);
    assert(engine.castVote(101, 3).accepted == false);           // double vote
    assert(engine.castVote(102, 1).accepted);
    assert(engine.castVote(103, 1).accepted);
    VoteResult fin = engine.castVote(104, 1);
    assert(fin.roundEnded || fin.awaitingMrWhiteGuess);
    assert(engine.getVoteOptions().size() == 3 || !engine.isMatchActive() || fin.awaitingMrWhiteGuess);

    // --- a full game must always terminate ---
    GameEngine g2;
    assert(g2.loadCategory("food"));
    for (int i = 0; i < 5; ++i) {
        assert(g2.addPlayer(200 + i, "P" + std::to_string(i)));
    }
    assert(g2.startMatch());
    int safety = 0;
    while (g2.isMatchActive() && safety++ < 20) {
        // clues
        while (g2.getPhase() == Phase::CLUES) {
            ClueResult c = g2.submitClue(g2.getCurrentSpeakerId(), "hint");
            assert(c.accepted);
            if (c.roundComplete) break;
        }
        g2.startDiscussion();
        g2.startDecision();
        g2.resolveDecision();                       // nobody answered -> next round
        assert(g2.getPhase() == Phase::CLUES);
        for (int i = 0; i < 1; ++i) { /* round 2 happens */ }
        while (g2.getPhase() == Phase::CLUES) {
            ClueResult c = g2.submitClue(g2.getCurrentSpeakerId(), "hint");
            if (c.roundComplete) break;
        }
        g2.startDiscussion();
        g2.startDecision();
        for (const auto& o : g2.getVoteOptions()) {
            g2.castDecision(200 + o.number - 1, true);
        }
        assert(g2.getPhase() == Phase::VOTING);
        // everyone votes for the first living player (that player votes for the second)
        auto opts = g2.getVoteOptions();
        VoteResult vr;
        for (const auto& voter : opts) {
            int target = (voter.number == opts[0].number) ? opts[1].number : opts[0].number;
            vr = g2.castVote(200 + voter.number - 1, target);
        }
        assert(vr.roundEnded);
        if (vr.awaitingMrWhiteGuess) {
            g2.submitMrWhiteGuess(g2.getPendingMrWhiteId(), "definitely-wrong");
        }
    }
    assert(!g2.isMatchActive() && g2.getPhase() == Phase::ENDED);

    // --- spies get the hint word only ~25% of the time ---
    int hinted = 0;
    const int trials = 600;
    for (int i = 0; i < trials; ++i) {
        GameEngine g;
        assert(g.loadCategory("food"));
        for (int k = 0; k < 3; ++k) {
            g.addPlayer(300 + k, "Q" + std::to_string(k));
        }
        assert(g.startMatch());
        for (const auto& a : g.getPlayerAssignments()) {
            if (a.secretPrompt.find("You are the SPY") != std::string::npos &&
                a.secretPrompt.find("Your word:") != std::string::npos) {
                ++hinted;
            }
        }
    }
    double rate = static_cast<double>(hinted) / trials;   // 1 spy per 3-player match
    assert(rate > 0.15 && rate < 0.35);

    // --- role setup chosen by the group admin ---
    {
        GameEngine g;
        assert(g.loadCategory("food"));
        g.setRoles(false, 2, 1);                       // needs at least 6 players
        for (int i = 0; i < 5; ++i) {
            g.addPlayer(400 + i, "R" + std::to_string(i));
        }
        assert(!g.startMatch());
        assert(!g.startError().empty());
        g.addPlayer(405, "R5");
        assert(g.startMatch());
    }

    // --- kick: lobby, clues, voting, win/lose ---
    {
        GameEngine g;
        assert(g.loadCategory("food"));
        for (int i = 0; i < 7; ++i) {
            g.addPlayer(500 + i, "K" + std::to_string(i));
        }
        KickResult lobbyKick = g.kickPlayer(506);
        assert(lobbyKick.ok && lobbyKick.wasLobby && g.playerCount() == 6);
        assert(g.startMatch());
        assert(!g.kickPlayer(999).ok);
        int64_t speaker = g.getCurrentSpeakerId();
        KickResult k = g.kickPlayer(speaker);
        assert(k.ok && k.wasCurrentSpeaker);
        assert(g.getCurrentSpeakerId() != speaker);
        assert(!g.kickPlayer(speaker).ok);             // already out
        // finish the round and vote with the 4 who are left
        while (g.getPhase() == Phase::CLUES) {
            ClueResult c = g.submitClue(g.getCurrentSpeakerId(), "hint");
            assert(c.accepted);
            if (c.roundComplete) break;
        }
        assert(g.getCluesThisRound() == 5);
        g.startDiscussion();
        g.startDecision();
        // nobody answered: timeout of the poll -> next round
        g.resolveDecision();
        assert(g.getPhase() == Phase::CLUES);
        assert(g.getCluesThisRound() == 0);
    }

    // --- voting time runs out ---
    {
        GameEngine g;
        assert(g.loadCategory("food"));
        for (int i = 0; i < 5; ++i) {
            g.addPlayer(600 + i, "V" + std::to_string(i));
        }
        assert(g.startMatch());
        int guard = 0;
        // every round: clues -> poll -> everybody votes now -> nobody votes -> timeout
        while (g.isMatchActive() && guard++ < 10) {
            while (g.getPhase() == Phase::CLUES) {
                ClueResult c = g.submitClue(g.getCurrentSpeakerId(), "hint");
                if (c.roundComplete) break;
            }
            g.startDiscussion();
            g.startDecision();
            for (const auto& o : g.getVoteOptions()) {
                g.castDecision(600 + o.number - 1, true);
            }
            assert(g.getPhase() == Phase::VOTING);
            VoteResult t = g.resolveVotesTimeout();    // nobody voted
            assert(t.roundEnded && !t.matchOver);
            assert(g.getPhase() == Phase::CLUES);
        }
    }
    {
        GameEngine g;
        assert(g.loadCategory("food"));
        for (int i = 0; i < 6; ++i) {
            g.addPlayer(700 + i, "W" + std::to_string(i));
        }
        assert(g.startMatch());
        while (g.getPhase() == Phase::CLUES) {
            ClueResult c = g.submitClue(g.getCurrentSpeakerId(), "hint");
            if (c.roundComplete) break;
        }
        g.startDiscussion();
        g.startDecision();
        for (const auto& o : g.getVoteOptions()) {
            g.castDecision(700 + o.number - 1, true);
        }
        assert(g.castVote(700, 2).accepted);
        // kick someone who has not voted: remaining voters still counted
        KickResult k = g.kickPlayer(705);
        assert(k.ok && !k.matchOver);
        VoteResult t = g.resolveVotesTimeout();        // one vote for player 2 -> eliminated
        assert(t.roundEnded);
        assert(g.getVoteOptions().size() == 4 || !g.isMatchActive() || t.awaitingMrWhiteGuess);
        if (t.awaitingMrWhiteGuess) {
            std::string msg = g.timeoutMrWhiteGuess();
            assert(!msg.empty());
        }
    }

    // --- 2 vs 2 tie: vote again, never a random kick; skip can end it ---
    {
        GameEngine g;
        assert(g.loadCategory("food"));
        for (int i = 0; i < 4; ++i) g.addPlayer(800 + i, "T" + std::to_string(i));
        assert(g.startMatch());
        while (g.getPhase() == Phase::CLUES) {
            if (g.submitClue(g.getCurrentSpeakerId(), "hint").roundComplete) break;
        }
        g.startDiscussion();
        g.startDecision();
        for (int i = 0; i < 4; ++i) g.castDecision(800 + i, true);
        assert(g.getPhase() == Phase::VOTING);
        assert(g.castVote(800, 2).accepted);   // 800,801 -> player 2 (801) / 1 (800)
        assert(g.castVote(801, 1).accepted);
        assert(g.castVote(802, 2).accepted);
        VoteResult r = g.castVote(803, 1);     // 2 votes each
        assert(r.tie && !r.roundEnded && !r.matchOver);
        assert(g.getVoteOptions().size() == 4);   // everybody still alive
        assert(g.getRound() == 1 && g.getPhase() == Phase::VOTING);   // vote again
        // second vote: confused -> everybody skips -> nobody leaves, more clues
        for (int i = 0; i < 3; ++i) assert(g.castVote(800 + i, 0).accepted);
        r = g.castVote(803, 0);
        assert(r.skipped && g.getRound() == 2 && g.getPhase() == Phase::CLUES);
    }
    // --- skip button: skip >= top player -> nobody leaves; skip outvoted -> player leaves ---
    {
        GameEngine g;
        assert(g.loadCategory("food"));
        for (int i = 0; i < 5; ++i) g.addPlayer(850 + i, "S" + std::to_string(i));
        assert(g.startMatch());
        auto toVoting = [&]() {
            while (g.getPhase() == Phase::CLUES) {
                if (g.submitClue(g.getCurrentSpeakerId(), "hint").roundComplete) break;
            }
            g.startDiscussion();
            g.startDecision();
            for (int i = 0; i < 5; ++i) g.castDecision(850 + i, true);
            assert(g.getPhase() == Phase::VOTING);
        };
        toVoting();
        assert(g.castVote(850, 0).accepted);    // skip
        assert(g.castVote(851, 0).accepted);
        assert(g.castVote(852, 0).accepted);
        assert(g.castVote(853, 1).accepted);
        VoteResult r = g.castVote(854, 1);      // 3 skips vs 2 votes
        assert(r.skipped && r.roundEnded && !r.tie);
        assert(g.getVoteOptions().size() == 5 && g.getRound() == 2);
        // everybody skips
        toVoting();
        for (int i = 0; i < 4; ++i) assert(g.castVote(850 + i, 0).accepted);
        r = g.castVote(854, 0);
        assert(r.skipped && g.getVoteOptions().size() == 5);
        // a clear majority beats skip: 3 for player 1, 2 skips
        toVoting();
        assert(g.castVote(850, 0).accepted);
        assert(g.castVote(851, 1).accepted);
        assert(g.castVote(852, 1).accepted);
        assert(g.castVote(853, 1).accepted);
        r = g.castVote(854, 0);
        assert(!r.skipped && !r.tie && r.roundEnded);
        assert(g.getVoteOptions().size() == 4 || !g.isMatchActive() || r.awaitingMrWhiteGuess);
    }
    // --- numbers stay fixed after a kick ---
    {
        GameEngine g;
        assert(g.loadCategory("food"));
        for (int i = 0; i < 6; ++i) g.addPlayer(900 + i, "N" + std::to_string(i));
        assert(g.startMatch());
        int64_t ids[7];
        for (int n = 1; n <= 6; ++n) ids[n] = g.userIdByNumber(n);
        assert(g.kickPlayer(ids[2]).ok);
        for (int n = 1; n <= 6; ++n) assert(g.userIdByNumber(n) == ids[n]);   // nobody moved up
        assert(g.kickPlayer(ids[4]).ok || !g.isMatchActive());
        if (g.isMatchActive()) {
            for (int n = 1; n <= 6; ++n) assert(g.userIdByNumber(n) == ids[n]);
            for (const auto& e : g.getKickList()) assert(g.userIdByNumber(e.first) != ids[2] && e.first != 2);
        }
    }

    std::cout << "All automated unit tests passed successfully!\n\n";
}

int main() {
    runAutomatedTests();

    GameEngine game;
    std::string category;
    std::cout << "Choose category (general, food, tech, uzbek): ";
    std::cin >> category;

    if (!game.loadCategory(category)) {
        std::cout << "Failed to load category. Make sure you run from the project root folder.\n";
        return 1;
    }

    int playerCount = 0;
    std::cout << "Enter number of players (3-10): ";
    std::cin >> playerCount;
    if (playerCount < 3 || playerCount > 10) {
        std::cout << "Invalid player count.\n";
        return 1;
    }

    for (int i = 0; i < playerCount; ++i) {
        std::string name;
        std::cout << "Enter name for Player " << (i + 1) << ": ";
        std::cin >> name;
        game.addPlayer(1000 + i, name);
    }

    game.startMatch();
    std::cout << "\n--- SECRET ROLES & WORDS ---\n";
    for (const auto& p : game.getPlayerAssignments()) {
        std::cout << "[" << p.name << "] -> " << p.secretPrompt << "\n\n";
    }

    while (game.isMatchActive()) {
        // clue phase
        std::cout << "\n=== Round " << game.getRound() << " : clues ===\n";
        while (game.getPhase() == Phase::CLUES) {
            std::string clue;
            std::cout << game.getCurrentSpeakerName() << ", your one-word clue: ";
            std::cin >> clue;
            ClueResult c = game.submitClue(game.getCurrentSpeakerId(), clue);
            if (!c.message.empty()) {
                std::cout << c.message << "\n";
            }
            if (c.roundComplete) {
                break;
            }
        }
        std::cout << game.getClueRecapText() << "\n";

        // discussion + poll
        game.startDiscussion();
        game.startDecision();
        std::string answer;
        std::cout << "Vote now? (y = vote now, n = another round, applies to everyone): ";
        std::cin >> answer;
        for (const auto& opt : game.getVoteOptions()) {
            DecisionResult dr = game.castDecision(1000 + opt.number - 1, answer == "y");
            if (dr.resolved) {
                std::cout << dr.message << "\n";
                break;
            }
        }
        if (game.getPhase() != Phase::VOTING) {
            continue;   // another round
        }

        // voting
        auto opts = game.getVoteOptions();
        for (const auto& voter : opts) {
            if (game.getPhase() != Phase::VOTING) {
                break;
            }
            int target = 0;
            std::cout << voter.name << ", vote for player number: ";
            std::cin >> target;
            VoteResult res = game.castVote(1000 + voter.number - 1, target);
            std::cout << res.feedbackMessage << "\n";
            if (res.awaitingMrWhiteGuess) {
                std::string guess;
                std::cout << "Mr. White, enter your final word guess: ";
                std::cin >> guess;
                std::cout << game.submitMrWhiteGuess(game.getPendingMrWhiteId(), guess) << "\n";
            }
            if (res.roundEnded || res.matchOver) {
                break;
            }
        }
    }

    std::cout << "\n" << game.getLeaderboardText() << "\n";
    return 0;
}
