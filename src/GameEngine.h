#ifndef GAME_ENGINE_H
#define GAME_ENGINE_H

#include <string>
#include <vector>
#include <map>
#include <set>
#include <cstdint>
#include <functional>
#include <utility>

enum class PlayerRole {
    CITIZEN,
    SPY,
    MR_WHITE
};

// The match moves through these phases in order; after a decision to
// "go another round" it loops back from DECISION to CLUES.
enum class Winner {
    NONE,
    CITIZENS,
    IMPOSTORS,
    MR_WHITE
};

enum class Phase {
    LOBBY,
    CLUES,            // each living player gives one word, one at a time
    DISCUSSION,       // free talk (timed by the Telegram layer)
    DECISION,         // poll: vote now or another round?
    VOTING,           // everyone votes someone out
    MR_WHITE_GUESS,   // eliminated Mr. White gets one guess
    ENDED
};

struct Player {
    int64_t userId;
    std::string name;
    PlayerRole role;
    bool alive;
    bool hasVoted;
    int votesReceived;
    int votedFor = -1;   // index into players, -1 = none, -2 = skip (see GameEngine::VOTE_SKIP)
    bool hasHint = true; // spies only: false = no word this match
    bool kicked = false; // removed by an admin (never counts as a winner)
    int cluesGiven = 0;  // must be > 0 to be paid
};

struct PlayerAssignment {
    int64_t userId;
    std::string name;
    std::string secretPrompt;
};

struct VoteOption {
    int number;          // 1-based player number
    std::string name;
    int votes;
};

struct VoteResult {
    bool accepted = false;
    bool roundEnded = false;
    bool matchOver = false;
    bool awaitingMrWhiteGuess = false;
    bool tie = false;               // top players tied: vote again
    bool skipped = false;           // "skip" beat (or matched) every player: nobody leaves, another clue round
    std::string feedbackMessage;
};

struct KickResult {
    bool ok = false;
    bool wasLobby = false;          // removed from the lobby (match not started yet)
    bool wasCurrentSpeaker = false; // it was this player's turn to give a clue
    bool matchOver = false;         // the kick ended the match
    std::string name;
    std::string message;            // error text when !ok, win text when matchOver
};

struct ClueResult {
    bool accepted = false;
    bool roundComplete = false;   // everyone has spoken
    std::string message;
};

struct DecisionResult {
    bool accepted = false;
    bool resolved = false;
    bool goToVote = false;        // true = vote now, false = another round
    std::string message;
};

class GameEngine {
public:
    static constexpr int VOTE_SKIP = -2;   // stored in Player::votedFor
    static constexpr int SKIP_TARGET = 0;  // castVote(voter, 0) = "skip" button
private:
    std::vector<Player> players;
    std::vector<int> speakingOrder;
    int lang = 0;
    int maxPlayers = 10;
    int maxWords = 3;
    int hintPercent = 25;         // chance that a Spy gets the hint word
    bool openVote = true;         // show who voted for whom
    int guessSeconds = 30;
    std::string tr(const std::string& key, const std::map<std::string, std::string>& vars = {}) const;
    std::vector<int> numberedList() const;
    std::vector<int> clueQueue;
    size_t cluePos;
    std::vector<std::string> clueLog;
    std::map<int64_t, bool> decisions;
    std::string currentCategory;
    std::string citizenWord;
    std::string spyWord;
    bool matchActive;
    int64_t pendingMrWhiteId;
    Phase phase;
    int round;
    Winner winner = Winner::NONE;
    // role setup chosen by the group admin (kept when a new game is created)
    bool autoRoles = true;
    int spyTarget = 1;
    int whiteTarget = 1;
    int cluesThisRound = 0;
    int voteAfter = 1;            // clue rounds needed before the first talk/vote
    int roundsSinceVote = 0;
    int tiesInRow = 0;
    std::set<int64_t> shields;    // players protected from one elimination
    std::function<void(const std::vector<std::pair<int64_t, std::string>>&)> winCallback;

    std::string toLowerCase(const std::string& text) const;
    std::string trim(const std::string& text) const;
    void updateLeaderboard(const std::vector<int64_t>& winnerIds);
    std::string checkWinCondition();
    void beginClueRound();
    VoteResult finishVoting(bool timedOut);
    VoteResult afterBallot(int voterIdx, int targetIdx, VoteResult res);

public:
    GameEngine();

    void setRules(int language, int players, int words, int hintChance, bool showVotes);
    int getLanguage() const;
    int getMaxWords() const { return maxWords; }
    void setVoteAfter(int rounds) { voteAfter = rounds < 1 ? 1 : rounds; }
    // call when a clue round is over: false = too early to vote, a new clue round has started
    bool finishClueRound();
    bool addShield(int64_t userId) { return isAlivePlayer(userId) && shields.insert(userId).second; }
    void setGuessSeconds(int s) { guessSeconds = s; }
    std::vector<std::pair<int, std::string>> getKickList() const;   // number (as shown) + name

    // lobby
    void resetGame();
    bool loadCategory(const std::string& category);
    bool addPlayer(int64_t userId, const std::string& name);
    size_t playerCount() const;
    std::string getCategory() const;
    std::string getLobbyStatus() const;

    // role setup: Auto = 1 spy (2 from 7 players) + 1 Mr. White (from 4 players)
    void setRoles(bool autoMode, int spies, int whites);
    bool isAutoRoles() const;
    void rolesForCount(size_t count, int& spies, int& whites) const;
    int minPlayersNeeded() const;
    std::string getRolesSummary() const;
    std::string startError() const;   // "" when startMatch() would work

    // match start
    bool startMatch();
    std::vector<PlayerAssignment> getPlayerAssignments() const;
    std::string getSpeakingOrderText() const;

    bool isMatchActive() const;
    Winner getWinner() const;   // who won the last finished match (NONE while playing)
    Phase getPhase() const;
    int getRound() const;

    // clue phase
    int64_t getCurrentSpeakerId() const;      // 0 if nobody
    std::string getCurrentSpeakerName() const;
    ClueResult submitClue(int64_t userId, const std::string& text);
    ClueResult skipCurrentSpeaker();
    std::string getClueRecapText() const;
    int getCluesThisRound() const;

    // discussion + "vote now or next round?" poll
    void startDiscussion();
    void startDecision();
    DecisionResult castDecision(int64_t userId, bool wantVote);
    DecisionResult resolveDecision();         // also used when the poll times out
    std::string getDecisionStatusText() const;
    DecisionResult recheckDecision();         // after a kick: did everybody left already answer?

    // voting
    std::vector<VoteOption> getVoteOptions() const;
    std::string getVoteStatusText() const;
    int getSkipVotes() const;                 // -1 when votes are hidden
    VoteResult castVote(int64_t voterId, int targetIndex);
    VoteResult resolveVotesTimeout();         // voting time is up: count what we have
    VoteResult recheckVotes();                // after a kick: did everybody left already vote?

    // Mr. White
    int64_t getPendingMrWhiteId() const;
    bool isAwaitingMrWhiteGuess(int64_t userId) const;
    std::string submitMrWhiteGuess(int64_t userId, const std::string& guess);
    std::string timeoutMrWhiteGuess();        // Mr. White did not answer in time

    // admin tools
    KickResult kickPlayer(int64_t userId);
    std::string getPlayersText() const;
    int64_t userIdByNumber(int number) const;  // 1-based, 0 if invalid

    std::string getLeaderboardText() const;

    // money / shop support
    // called once with the winners (id, name) whenever a match ends
    void setWinCallback(std::function<void(const std::vector<std::pair<int64_t, std::string>>&)> cb);
    bool isAlivePlayer(int64_t userId) const;
    bool isCitizenPlayer(int64_t userId) const;
    std::string revealCitizenWord() const;
    std::string revealWordHint() const;                    // "starts with 'P' and has 4 letters"
    std::string pickInnocentName(int64_t buyerId) const;   // a living Citizen (not the buyer), or ""
};

#endif
