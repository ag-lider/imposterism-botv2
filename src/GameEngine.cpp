#include "GameEngine.h"
#include "Messages.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <random>
#include <cctype>
#include <filesystem>

// lower-cases and unifies text so "O‘zbek", "o'zbek", "Ёлка"/"елка" or accented letters compare equal
static std::string normalizeText(const std::string& in) {
    static const std::vector<std::pair<std::string, std::string>> MAP = {
        {"‘", "'"}, {"’", "'"}, {"ʻ", "'"}, {"ʼ", "'"}, {"`", "'"}, {"´", "'"},
        {"İ", "i"}, {"ı", "i"}, {"Ş", "s"}, {"ş", "s"}, {"Ğ", "g"}, {"ğ", "g"}, {"Ç", "c"}, {"ç", "c"},
        {"Ö", "o"}, {"ö", "o"}, {"Ü", "u"}, {"ü", "u"}, {"É", "e"}, {"é", "e"}, {"è", "e"}, {"ê", "e"}, {"È", "e"},
        {"à", "a"}, {"â", "a"}, {"á", "a"}, {"Á", "a"}, {"î", "i"}, {"í", "i"}, {"ï", "i"}, {"ô", "o"}, {"ó", "o"},
        {"û", "u"}, {"ù", "u"}, {"ú", "u"}, {"ñ", "n"}, {"Ñ", "n"},
        {"أ", "ا"}, {"إ", "ا"}, {"آ", "ا"}, {"ة", "ه"}, {"ى", "ي"}, {"ё", "е"}, {"Ё", "е"}};
    std::string s = in;
    for (const auto& m : MAP) {
        for (size_t p = 0; (p = s.find(m.first, p)) != std::string::npos; p += m.second.size()) {
            s.replace(p, m.first.size(), m.second);
        }
    }
    std::string out;
    bool space = false;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char a = static_cast<unsigned char>(s[i]);
        unsigned char b = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;
        if (std::isspace(a) || a == '_' || a == '-' || (a < 128 && std::ispunct(a) && a != '\'')) {
            space = !out.empty();
            continue;
        }
        if (a == 0xD9 && b >= 0x8B && b <= 0x92) {   // Arabic vowel marks
            ++i;
            continue;
        }
        if (space) {
            out += ' ';
            space = false;
        }
        if (a == 0xD0 && b >= 0x90 && b <= 0x9F) {          // Cyrillic А-П
            out += '\xD0';
            out += static_cast<char>(b + 0x20);
            ++i;
        } else if (a == 0xD0 && b >= 0xA0 && b <= 0xAF) {   // Cyrillic Р-Я
            out += '\xD1';
            out += static_cast<char>(b - 0x20);
            ++i;
        } else {
            out += static_cast<char>(std::tolower(a));
        }
    }
    return out;
}

static size_t utf8Length(const std::string& s) {
    size_t n = 0;
    for (unsigned char ch : s) {
        if ((ch & 0xC0) != 0x80) {
            ++n;
        }
    }
    return n;
}

std::string GameEngine::tr(const std::string& key, const std::map<std::string, std::string>& vars) const {
    return Msg::fmt(lang, key, vars);
}

void GameEngine::setRules(int language, int players_, int words, int hintChance, bool showVotes) {
    lang = language;
    maxPlayers = std::min(10, std::max(3, players_));
    maxWords = std::max(1, words);
    hintPercent = std::min(100, std::max(0, hintChance));
    openVote = showVotes;
}

int GameEngine::getLanguage() const {
    return lang;
}

// during a match: the fixed speaking order drawn at the start (everybody keeps their number
// until the end, even after kicks or eliminations); in the lobby: join order
std::vector<int> GameEngine::numberedList() const {
    if (matchActive) {
        return speakingOrder;
    }
    std::vector<int> all;
    for (size_t i = 0; i < players.size(); ++i) {
        all.push_back(static_cast<int>(i));
    }
    return all;
}

GameEngine::GameEngine()
    : cluePos(0), matchActive(false), pendingMrWhiteId(0), phase(Phase::LOBBY), round(0) {}

std::string GameEngine::toLowerCase(const std::string& text) const {
    std::string result = text;
    for (char& c : result) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return result;
}

std::string GameEngine::trim(const std::string& text) const {
    size_t start = 0;
    size_t end = text.size();
    while (start < end && std::isspace(static_cast<unsigned char>(text[start]))) {
        ++start;
    }
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(start, end - start);
}

void GameEngine::resetGame() {
    players.clear();
    speakingOrder.clear();
    clueQueue.clear();
    clueLog.clear();
    decisions.clear();
    cluePos = 0;
    citizenWord.clear();
    spyWord.clear();
    matchActive = false;
    pendingMrWhiteId = 0;
    phase = Phase::LOBBY;
    round = 0;
    winner = Winner::NONE;
}

bool GameEngine::loadCategory(const std::string& category) {
    std::string cleanCat = toLowerCase(category);
    if (cleanCat.empty()) {
        return false;
    }
    if (cleanCat == "random") {
        static const std::vector<std::string> all = {"general", "food", "tech", "uzbek", "animals", "sports", "school", "places"};
        std::random_device rdCat;
        cleanCat = all[rdCat() % all.size()];
    }
    for (char c : cleanCat) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') {
            return false;
        }
    }

    static const std::vector<std::string> CODES = {"en", "uz", "ru", "ar", "es", "fr", "tr"};
    std::vector<std::pair<std::string, std::string>> wordPairs;
    auto strip = [](std::string& s) {
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) {
            s.pop_back();
        }
    };
    std::string line;
    // words/<category>.txt: the original English lists (the Uzbek one also fits the Uzbek language)
    if (lang == 0 || (lang == 1 && cleanCat == "uzbek")) {
        std::ifstream file("words/" + cleanCat + ".txt");
        while (std::getline(file, line)) {
            strip(line);
            size_t pipePos = line.find('|');
            if (pipePos != std::string::npos && pipePos > 0 && pipePos + 1 < line.size()) {
                wordPairs.push_back({line.substr(0, pipePos), line.substr(pipePos + 1)});
            }
        }
    }
    // words/multi.txt: category~en=en~uz=uz~ru=ru~ar=ar~es=es~fr=fr~tr=tr
    std::ifstream multi("words/multi.txt");
    while (std::getline(multi, line)) {
        strip(line);
        std::vector<std::string> cols;
        std::istringstream row(line);
        std::string col;
        while (std::getline(row, col, '~')) {
            cols.push_back(col);
        }
        if (cols.size() != CODES.size() + 1 || cols[0] != cleanCat) {
            continue;
        }
        const std::string& cell = cols[static_cast<size_t>(lang) + 1];
        size_t eq = cell.find('=');
        if (eq != std::string::npos && eq > 0 && eq + 1 < cell.size()) {
            wordPairs.push_back({cell.substr(0, eq), cell.substr(eq + 1)});
        }
    }

    if (wordPairs.empty()) {
        return false;
    }

    std::random_device rd;
    std::mt19937 rng(rd());
    std::uniform_int_distribution<size_t> dist(0, wordPairs.size() - 1);
    size_t idx = dist(rng);

    currentCategory = cleanCat;
    citizenWord = wordPairs[idx].first;
    spyWord = wordPairs[idx].second;
    return true;
}

bool GameEngine::addPlayer(int64_t userId, const std::string& name) {
    if (matchActive || static_cast<int>(players.size()) >= maxPlayers) {
        return false;
    }
    for (const auto& p : players) {
        if (p.userId == userId) {
            return false;
        }
    }
    std::string safeName = name;
    for (char& c : safeName) {
        if (c == '|' || c == '\n' || c == '\r') {
            c = ' ';   // '|' in a name could forge leaderboard scores
        }
    }
    players.push_back({userId, safeName, PlayerRole::CITIZEN, true, false, 0, -1});
    return true;
}

std::string GameEngine::getCategory() const {
    return currentCategory;
}

size_t GameEngine::playerCount() const {
    return players.size();
}

std::string GameEngine::getLobbyStatus() const {
    std::ostringstream oss;
    oss << tr("lobby_players", {{"count", std::to_string(players.size())}, {"max", std::to_string(maxPlayers)}}) << "\n";
    for (const auto& p : players) {
        oss << "🙋 " << p.name << "\n";
    }
    int need = std::min(minPlayersNeeded(), maxPlayers) - static_cast<int>(players.size());
    if (need > 0) {
        oss << "\n" << tr("lobby_need", {{"n", std::to_string(need)}});
    } else {
        oss << "\n" << tr("lobby_ready");
    }
    return oss.str();
}

void GameEngine::beginClueRound() {
    phase = Phase::CLUES;
    clueQueue.clear();
    for (int idx : speakingOrder) {
        if (players[idx].alive) {
            clueQueue.push_back(idx);
        }
    }
    cluePos = 0;
    cluesThisRound = 0;
    decisions.clear();
}

void GameEngine::setRoles(bool autoMode, int spies, int whites) {
    autoRoles = autoMode;
    spyTarget = std::max(0, spies);
    whiteTarget = std::max(0, whites);
}

bool GameEngine::isAutoRoles() const {
    return autoRoles;
}

void GameEngine::rolesForCount(size_t count, int& spies, int& whites) const {
    if (autoRoles) {
        spies = (count >= 7) ? 2 : 1;
        whites = (count >= 4) ? 1 : 0;
    } else {
        spies = spyTarget;
        whites = whiteTarget;
    }
}

int GameEngine::minPlayersNeeded() const {
    if (autoRoles) {
        return 3;
    }
    return std::max(3, 2 * (spyTarget + whiteTarget));
}

std::string GameEngine::getRolesSummary() const {
    if (autoRoles) {
        return tr("roles_auto");
    }
    return tr("roles_manual", {{"spies", std::to_string(spyTarget)}, {"whites", std::to_string(whiteTarget)},
                               {"min", std::to_string(minPlayersNeeded())}});
}

std::string GameEngine::startError() const {
    if (matchActive) {
        return tr("err_running");
    }
    if (players.size() < 3) {
        return tr("err_players", {{"min", "3"}});
    }
    if (citizenWord.empty()) {
        return tr("err_nowords");
    }
    int s = 0;
    int w = 0;
    rolesForCount(players.size(), s, w);
    if (s + w < 1 || static_cast<int>(players.size()) < 2 * (s + w)) {
        return tr("err_players", {{"min", std::to_string(std::max(3, 2 * (s + w)))}});
    }
    return "";
}

bool GameEngine::startMatch() {
    if (!startError().empty()) {
        return false;
    }

    size_t count = players.size();
    std::vector<PlayerRole> roles(count, PlayerRole::CITIZEN);

    int spyCount = 0;
    int whiteCount = 0;
    rolesForCount(count, spyCount, whiteCount);
    size_t slot = 0;
    for (int i = 0; i < spyCount; ++i) {
        roles[slot++] = PlayerRole::SPY;
    }
    for (int i = 0; i < whiteCount; ++i) {
        roles[slot++] = PlayerRole::MR_WHITE;
    }

    std::random_device rd;
    std::mt19937 rng(rd());
    std::shuffle(roles.begin(), roles.end(), rng);

    speakingOrder.clear();
    for (size_t i = 0; i < count; ++i) {
        players[i].role = roles[i];
        players[i].alive = true;
        players[i].hasVoted = false;
        players[i].votesReceived = 0;
        players[i].votedFor = -1;
        players[i].hasHint = true;
        players[i].kicked = false;
        players[i].cluesGiven = 0;
        if (roles[i] == PlayerRole::SPY) {
            std::bernoulli_distribution getsHint(hintPercent / 100.0);
            players[i].hasHint = getsHint(rng);
        }
        speakingOrder.push_back(static_cast<int>(i));
    }

    std::shuffle(speakingOrder.begin(), speakingOrder.end(), rng);
    matchActive = true;
    pendingMrWhiteId = 0;
    round = 1;
    clueLog.clear();
    roundsSinceVote = 0;
    tiesInRow = 0;
    shields.clear();
    beginClueRound();
    return true;
}

std::vector<PlayerAssignment> GameEngine::getPlayerAssignments() const {
    std::vector<PlayerAssignment> list;
    for (const auto& p : players) {
        PlayerAssignment item;
        item.userId = p.userId;
        item.name = p.name;
        if (p.role == PlayerRole::CITIZEN) {
            item.secretPrompt = tr("role_citizen", {{"word", citizenWord}});
        } else if (p.role == PlayerRole::SPY && p.hasHint) {
            item.secretPrompt = tr("role_spy", {{"word", spyWord}});
        } else if (p.role == PlayerRole::SPY) {
            item.secretPrompt = tr("role_spy_noword");
        } else {
            item.secretPrompt = tr("role_white");
        }
        list.push_back(item);
    }
    return list;
}

std::string GameEngine::getSpeakingOrderText() const {
    std::ostringstream oss;
    oss << tr("order_title") << "\n";
    for (size_t n = 0; n < speakingOrder.size(); ++n) {   // numbers never change during a match
        const Player& p = players[speakingOrder[n]];
        if (p.alive) {
            oss << (n + 1) << ". 🎙️ " << p.name << "\n";
        }
    }
    return oss.str();
}

bool GameEngine::isMatchActive() const {
    return matchActive;
}

Winner GameEngine::getWinner() const {
    return winner;
}

Phase GameEngine::getPhase() const {
    return phase;
}

int GameEngine::getRound() const {
    return round;
}

// ---------------------------------------------------------------- clues

int64_t GameEngine::getCurrentSpeakerId() const {
    if (phase != Phase::CLUES || cluePos >= clueQueue.size()) {
        return 0;
    }
    return players[clueQueue[cluePos]].userId;
}

std::string GameEngine::getCurrentSpeakerName() const {
    if (phase != Phase::CLUES || cluePos >= clueQueue.size()) {
        return "";
    }
    return players[clueQueue[cluePos]].name;
}

ClueResult GameEngine::submitClue(int64_t userId, const std::string& text) {
    ClueResult r;
    if (phase != Phase::CLUES || cluePos >= clueQueue.size()) {
        r.message = tr("not_now");
        return r;
    }
    Player& p = players[clueQueue[cluePos]];
    if (p.userId != userId) {
        return r;   // not their turn: stay silent so normal chatter is ignored
    }

    // collapse runs of spaces and count the words
    std::istringstream words(trim(text));
    std::string word;
    std::string clue;
    int count = 0;
    while (words >> word) {
        clue += (count++ ? " " : "") + word;
    }
    if (count == 0 || count > maxWords) {
        r.message = tr("clue_toomany", {{"name", p.name}, {"words", std::to_string(maxWords)}});
        return r;
    }
    if (utf8Length(clue) > static_cast<size_t>(20 * maxWords)) {
        r.message = tr("clue_long", {{"name", p.name}});
        return r;
    }

    std::string own;
    if (p.role == PlayerRole::CITIZEN) {
        own = citizenWord;
    } else if (p.role == PlayerRole::SPY && p.hasHint) {
        own = spyWord;
    }
    // the secret word may not appear as a whole word (or phrase) inside the hint
    if (!own.empty() && (" " + normalizeText(clue) + " ").find(" " + normalizeText(own) + " ") != std::string::npos) {
        r.message = tr("clue_secret", {{"name", p.name}});
        return r;
    }

    clueLog.push_back("💬 R" + std::to_string(round) + " • " + p.name + ": " + clue);
    ++cluePos;
    ++cluesThisRound;
    ++p.cluesGiven;
    r.accepted = true;
    r.roundComplete = (cluePos >= clueQueue.size());
    return r;
}

ClueResult GameEngine::skipCurrentSpeaker() {
    ClueResult r;
    if (phase != Phase::CLUES || cluePos >= clueQueue.size()) {
        return r;
    }
    const Player& p = players[clueQueue[cluePos]];
    clueLog.push_back("💤 R" + std::to_string(round) + " • " + p.name + ": " + tr("no_clue"));
    ++cluePos;
    r.accepted = true;
    r.roundComplete = (cluePos >= clueQueue.size());
    r.message = tr("skipped", {{"name", p.name}});
    return r;
}

int GameEngine::getCluesThisRound() const {
    return cluesThisRound;
}

std::string GameEngine::getClueRecapText() const {
    std::ostringstream oss;
    oss << tr("recap_title") << "\n";
    for (const auto& line : clueLog) {
        oss << line << "\n";
    }
    return oss.str();
}

// ------------------------------------------------- discussion & decision

bool GameEngine::finishClueRound() {
    if (!matchActive) {
        return false;
    }
    if (++roundsSinceVote >= voteAfter) {
        return true;
    }
    ++round;
    beginClueRound();
    return false;
}

void GameEngine::startDiscussion() {
    if (matchActive) {
        phase = Phase::DISCUSSION;
    }
}

void GameEngine::startDecision() {
    if (matchActive) {
        phase = Phase::DECISION;
        decisions.clear();
    }
}

DecisionResult GameEngine::castDecision(int64_t userId, bool wantVote) {
    DecisionResult r;
    if (!matchActive || phase != Phase::DECISION) {
        r.message = tr("not_now");
        return r;
    }
    bool isAlive = false;
    for (const auto& p : players) {
        if (p.userId == userId && p.alive) {
            isAlive = true;
            break;
        }
    }
    if (!isAlive) {
        r.message = tr("only_alive");
        return r;
    }

    decisions[userId] = wantVote;
    r.accepted = true;

    int aliveCount = 0;
    for (const auto& p : players) {
        if (p.alive) {
            ++aliveCount;
        }
    }
    if (static_cast<int>(decisions.size()) >= aliveCount) {
        DecisionResult resolved = resolveDecision();
        resolved.accepted = true;
        return resolved;
    }
    r.message = tr("recorded");
    return r;
}

DecisionResult GameEngine::resolveDecision() {
    DecisionResult r;
    if (!matchActive || phase != Phase::DECISION) {
        return r;
    }
    int yes = 0;
    int no = 0;
    for (const auto& d : decisions) {
        if (d.second) {
            ++yes;
        } else {
            ++no;
        }
    }
    r.accepted = true;
    r.resolved = true;

    if (yes > no) {
        phase = Phase::VOTING;
        for (auto& p : players) {
            p.hasVoted = false;
            p.votesReceived = 0;
            p.votedFor = -1;
        }
        r.goToVote = true;
        r.message = tr("poll_now", {{"yes", std::to_string(yes)}, {"no", std::to_string(no)}});
    } else {
        ++round;
        beginClueRound();
        r.goToVote = false;
        r.message = tr("poll_next", {{"yes", std::to_string(yes)}, {"no", std::to_string(no)},
                                     {"round", std::to_string(round)}});
    }
    return r;
}

DecisionResult GameEngine::recheckDecision() {
    DecisionResult r;
    if (!matchActive || phase != Phase::DECISION) {
        return r;
    }
    int alive = 0;
    for (const auto& p : players) {
        if (p.alive) {
            ++alive;
        }
    }
    if (alive > 0 && static_cast<int>(decisions.size()) >= alive) {
        r = resolveDecision();
        r.accepted = true;
    }
    return r;
}

std::string GameEngine::getDecisionStatusText() const {
    int yes = 0;
    int no = 0;
    int alive = 0;
    for (const auto& d : decisions) {
        if (d.second) {
            ++yes;
        } else {
            ++no;
        }
    }
    for (const auto& p : players) {
        if (p.alive) {
            ++alive;
        }
    }
    return tr("poll_status", {{"yes", std::to_string(yes)}, {"no", std::to_string(no)},
                              {"wait", std::to_string(alive - yes - no)}});
}

// --------------------------------------------------------------- voting

std::vector<VoteOption> GameEngine::getVoteOptions() const {
    std::vector<VoteOption> opts;
    for (size_t i = 0; i < players.size(); ++i) {
        if (players[i].alive) {
            opts.push_back({static_cast<int>(i + 1), players[i].name, openVote ? players[i].votesReceived : -1});
        }
    }
    return opts;
}

std::string GameEngine::getVoteStatusText() const {
    int alive = 0;
    int voted = 0;
    for (const auto& p : players) {
        if (p.alive) {
            ++alive;
            if (p.hasVoted) {
                ++voted;
            }
        }
    }
    std::ostringstream oss;
    oss << tr("vote_status", {{"voted", std::to_string(voted)}, {"alive", std::to_string(alive)}}) << "\n";
    for (const auto& p : players) {
        if (openVote && p.alive && p.hasVoted && p.votedFor >= 0) {
            oss << "👉 " << p.name << " → " << players[p.votedFor].name << "\n";
        } else if (openVote && p.alive && p.hasVoted && p.votedFor == VOTE_SKIP) {
            oss << "👉 " << p.name << " → " << tr("btn_voteskip") << "\n";
        }
    }
    return oss.str();
}

int GameEngine::getSkipVotes() const {
    if (!openVote) {
        return -1;
    }
    int n = 0;
    for (const auto& p : players) {
        if (p.alive && p.hasVoted && p.votedFor == VOTE_SKIP) {
            ++n;
        }
    }
    return n;
}

VoteResult GameEngine::castVote(int64_t voterId, int targetIndex) {
    VoteResult res;
    if (!matchActive || phase != Phase::VOTING) {
        res.feedbackMessage = tr("not_now");
        return res;
    }

    int voterIdx = -1;
    for (size_t i = 0; i < players.size(); ++i) {
        if (players[i].userId == voterId) {
            voterIdx = static_cast<int>(i);
            break;
        }
    }

    if (voterIdx == -1 || !players[voterIdx].alive) {
        res.feedbackMessage = tr("only_alive");
        return res;
    }
    if (players[voterIdx].hasVoted) {
        res.feedbackMessage = tr("vote_already");
        return res;
    }

    if (targetIndex == SKIP_TARGET) {
        players[voterIdx].hasVoted = true;
        players[voterIdx].votedFor = VOTE_SKIP;
        res.accepted = true;
        return afterBallot(voterIdx, -1, res);
    }

    int targetIdx = targetIndex - 1;
    if (targetIdx < 0 || targetIdx >= static_cast<int>(players.size()) || !players[targetIdx].alive) {
        res.feedbackMessage = tr("vote_invalid");
        return res;
    }
    if (targetIdx == voterIdx) {
        res.feedbackMessage = tr("vote_self");
        return res;
    }

    players[voterIdx].hasVoted = true;
    players[voterIdx].votedFor = targetIdx;
    players[targetIdx].votesReceived++;
    res.accepted = true;
    return afterBallot(voterIdx, targetIdx, res);
}

// shared tail of castVote: report progress or finish when everybody has voted
VoteResult GameEngine::afterBallot(int voterIdx, int targetIdx, VoteResult res) {
    int aliveCount = 0;
    int votedCount = 0;
    for (const auto& p : players) {
        if (p.alive) {
            aliveCount++;
            if (p.hasVoted) {
                votedCount++;
            }
        }
    }

    if (votedCount < aliveCount) {
        res.feedbackMessage = players[voterIdx].name + " voted for " +
                              (targetIdx < 0 ? tr("btn_voteskip") : players[targetIdx].name) +
                              " (" + std::to_string(votedCount) + "/" + std::to_string(aliveCount) + " votes cast).";
        return res;
    }

    return finishVoting(false);
}

VoteResult GameEngine::resolveVotesTimeout() {
    if (!matchActive || phase != Phase::VOTING) {
        return VoteResult();
    }
    return finishVoting(true);
}

VoteResult GameEngine::recheckVotes() {
    VoteResult r;
    if (!matchActive || phase != Phase::VOTING) {
        return r;
    }
    int alive = 0;
    int voted = 0;
    for (const auto& p : players) {
        if (p.alive) {
            ++alive;
            if (p.hasVoted) {
                ++voted;
            }
        }
    }
    if (alive > 0 && voted >= alive) {
        return finishVoting(false);
    }
    return r;
}

// counts the votes that were cast; timedOut = some players never voted
VoteResult GameEngine::finishVoting(bool timedOut) {
    VoteResult res;
    res.accepted = true;

    int maxVotes = -1;
    std::vector<int> topCandidates;
    for (size_t i = 0; i < players.size(); ++i) {
        if (players[i].alive) {
            if (players[i].votesReceived > maxVotes) {
                maxVotes = players[i].votesReceived;
                topCandidates.clear();
                topCandidates.push_back(static_cast<int>(i));
            } else if (players[i].votesReceived == maxVotes) {
                topCandidates.push_back(static_cast<int>(i));
            }
        }
    }

    int skipVotes = 0;
    for (auto& p : players) {
        if (p.alive && p.hasVoted && p.votedFor == VOTE_SKIP) {
            ++skipVotes;
        }
        p.hasVoted = false;
        p.votesReceived = 0;
        p.votedFor = -1;
    }

    // a second tie in a row: stop re-voting, nobody leaves
    bool secondTie = false;
    if (topCandidates.size() > 1 && !(skipVotes > 0 && skipVotes >= maxVotes)) {
        secondTie = ++tiesInRow >= 2;
    }
    if (topCandidates.size() == 1 || secondTie || timedOut || (skipVotes > 0 && skipVotes >= maxVotes)) {
        tiesInRow = 0;
        roundsSinceVote = 0;
    }

    // "skip" matched or beat every player: nobody leaves, everybody gives more clues
    if (skipVotes > 0 && skipVotes >= maxVotes) {
        ++round;
        beginClueRound();
        res.skipped = true;
        res.roundEnded = true;
        res.feedbackMessage = tr("vote_skipped", {{"round", std::to_string(round)}});
        return res;
    }

    if ((timedOut || secondTie) && (secondTie || maxVotes <= 0 || topCandidates.size() > 1)) {
        // nobody voted, or no clear winner: nobody leaves, the game moves on
        ++round;
        beginClueRound();
        res.roundEnded = true;
        res.feedbackMessage = tr("vote_timeout", {{"round", std::to_string(round)}});
        return res;
    }

    if (topCandidates.size() > 1) {
        res.tie = true;
        res.feedbackMessage = tr("tie");
        return res;
    }

    int eliminatedIdx = topCandidates[0];
    if (shields.erase(players[eliminatedIdx].userId) > 0) {
        ++round;
        beginClueRound();
        res.skipped = true;
        res.roundEnded = true;
        res.feedbackMessage = "\xF0\x9F\x9B\xA1 " + players[eliminatedIdx].name + " — SHIELD! (round " + std::to_string(round) + ")";
        return res;
    }
    players[eliminatedIdx].alive = false;
    res.roundEnded = true;

    if (players[eliminatedIdx].role == PlayerRole::MR_WHITE) {
        pendingMrWhiteId = players[eliminatedIdx].userId;
        phase = Phase::MR_WHITE_GUESS;
        res.awaitingMrWhiteGuess = true;
        res.feedbackMessage = tr("white_prompt", {{"name", players[eliminatedIdx].name}, {"seconds", std::to_string(guessSeconds)}});
        return res;
    }

    std::string roleName = tr(players[eliminatedIdx].role == PlayerRole::SPY ? "role_name_spy" : "role_name_citizen");
    const std::string eliminatedText = tr("eliminated", {{"name", players[eliminatedIdx].name}, {"role", roleName}});
    std::string winMsg = checkWinCondition();
    if (!winMsg.empty()) {
        res.matchOver = true;
        res.feedbackMessage = eliminatedText + "\n\n" + winMsg;
    } else {
        ++round;
        beginClueRound();
        res.feedbackMessage = eliminatedText + "\n\n" + tr("continues", {{"round", std::to_string(round)}});
    }
    return res;
}

// ------------------------------------------------------------ Mr. White

int64_t GameEngine::getPendingMrWhiteId() const {
    return pendingMrWhiteId;
}

bool GameEngine::isAwaitingMrWhiteGuess(int64_t userId) const {
    return matchActive && pendingMrWhiteId != 0 && pendingMrWhiteId == userId;
}

std::string GameEngine::submitMrWhiteGuess(int64_t userId, const std::string& guess) {
    if (!isAwaitingMrWhiteGuess(userId)) {
        return "";
    }

    std::string cleanGuess = normalizeText(guess);

    pendingMrWhiteId = 0;
    if (cleanGuess == normalizeText(citizenWord)) {
        matchActive = false;
        phase = Phase::ENDED;
        winner = Winner::MR_WHITE;
        updateLeaderboard({userId});
        return tr("white_correct", {{"word", citizenWord}});
    }

    std::string winMsg = checkWinCondition();
    if (!winMsg.empty()) {
        return tr("white_wrong_over", {{"guess", guess}}) + "\n\n" + winMsg;
    }
    ++round;
    beginClueRound();
    return tr("white_wrong_continue", {{"round", std::to_string(round)}});
}

std::string GameEngine::timeoutMrWhiteGuess() {
    if (!matchActive || pendingMrWhiteId == 0) {
        return "";
    }
    std::string who;
    for (const auto& p : players) {
        if (p.userId == pendingMrWhiteId) {
            who = p.name;
        }
    }
    pendingMrWhiteId = 0;
    std::string head = tr("white_timeout", {{"name", who}});
    std::string winMsg = checkWinCondition();
    if (!winMsg.empty()) {
        return head + "\n\n" + winMsg;
    }
    ++round;
    beginClueRound();
    return head + "\n" + tr("continues", {{"round", std::to_string(round)}});
}

// ------------------------------------------------------------ admin tools

KickResult GameEngine::kickPlayer(int64_t userId) {
    KickResult r;
    int idx = -1;
    for (size_t i = 0; i < players.size(); ++i) {
        if (players[i].userId == userId) {
            idx = static_cast<int>(i);
            break;
        }
    }
    if (idx < 0) {
        r.message = tr("kick_notin");
        return r;
    }
    r.name = players[idx].name;

    if (!matchActive) {
        if (phase != Phase::LOBBY) {
            r.message = tr("kick_nogame");
            return r;
        }
        players.erase(players.begin() + idx);
        r.ok = true;
        r.wasLobby = true;
        return r;
    }
    if (phase == Phase::MR_WHITE_GUESS) {
        r.message = tr("kick_wait");
        return r;
    }
    if (!players[idx].alive) {
        r.message = tr("kick_out");
        return r;
    }

    // take the player out of the clue queue
    if (phase == Phase::CLUES && cluePos < clueQueue.size() && clueQueue[cluePos] == idx) {
        r.wasCurrentSpeaker = true;
    }
    for (size_t q = 0; q < clueQueue.size(); ++q) {
        if (clueQueue[q] == idx) {
            if (q < cluePos) {
                --cluePos;
            }
            clueQueue.erase(clueQueue.begin() + static_cast<std::ptrdiff_t>(q));
            break;
        }
    }

    players[idx].alive = false;
    players[idx].kicked = true;
    decisions.erase(userId);

    if (phase == Phase::VOTING) {
        // the kicked player's own vote disappears...
        if (players[idx].hasVoted && players[idx].votedFor >= 0) {
            players[players[idx].votedFor].votesReceived--;   // (a skip vote has nothing to take back)
        }
        players[idx].hasVoted = false;
        players[idx].votedFor = -1;
        players[idx].votesReceived = 0;
        // ...and people who voted for them may vote again
        for (auto& p : players) {
            if (p.alive && p.hasVoted && p.votedFor == idx) {
                p.hasVoted = false;
                p.votedFor = -1;
            }
        }
    }

    r.ok = true;
    std::string winMsg = checkWinCondition();
    if (!winMsg.empty()) {
        r.matchOver = true;
        r.message = winMsg;
    }
    return r;
}

std::string GameEngine::getPlayersText() const {
    std::ostringstream oss;
    oss << tr("players_title") << "\n";
    const std::vector<int> list = numberedList();
    for (size_t n = 0; n < list.size(); ++n) {
        const Player& p = players[list[n]];
        const char* mark = "🙋";
        if (matchActive) {
            mark = p.kicked ? "🥾" : (p.alive ? "🟢" : "💀");
        }
        oss << (n + 1) << ". " << mark << " " << p.name << "\n";
    }
    return oss.str();
}

int64_t GameEngine::userIdByNumber(int number) const {
    const std::vector<int> list = numberedList();
    if (number < 1 || number > static_cast<int>(list.size())) {
        return 0;
    }
    return players[list[number - 1]].userId;
}

std::vector<std::pair<int, std::string>> GameEngine::getKickList() const {
    std::vector<std::pair<int, std::string>> out;
    const std::vector<int> list = numberedList();
    for (size_t n = 0; n < list.size(); ++n) {
        if (players[list[n]].alive || !matchActive) {
            out.push_back({static_cast<int>(n + 1), players[list[n]].name});
        }
    }
    return out;
}

// ---------------------------------------------------- win + leaderboard

std::string GameEngine::checkWinCondition() {
    int aliveCitizens = 0;
    int aliveImpostors = 0;
    std::vector<int64_t> citizenIds;
    std::vector<int64_t> impostorIds;

    for (const auto& p : players) {
        if (p.kicked) {
            continue;   // kicked players neither count nor win
        }
        if (p.role == PlayerRole::CITIZEN) {
            citizenIds.push_back(p.userId);
            if (p.alive) {
                aliveCitizens++;
            }
        } else {
            impostorIds.push_back(p.userId);
            if (p.alive) {
                aliveImpostors++;
            }
        }
    }

    if (aliveImpostors == 0) {
        matchActive = false;
        phase = Phase::ENDED;
        winner = Winner::CITIZENS;
        updateLeaderboard(citizenIds);
        return tr("win_citizens", {{"word", citizenWord}, {"spy_word", spyWord}});
    }

    if (aliveImpostors >= aliveCitizens) {
        matchActive = false;
        phase = Phase::ENDED;
        winner = Winner::IMPOSTORS;
        updateLeaderboard(impostorIds);
        return tr("win_impostors", {{"word", citizenWord}, {"spy_word", spyWord}});
    }

    return "";
}

void GameEngine::updateLeaderboard(const std::vector<int64_t>& winnerIds) {
    std::error_code ec;
    std::filesystem::create_directories("data", ec);

    std::map<std::string, int> scores;
    std::ifstream inFile("data/leaderboard.txt");
    std::string line;
    while (std::getline(inFile, line)) {
        size_t sep = line.find('|');
        if (sep != std::string::npos) {
            try {
                scores[line.substr(0, sep)] = std::stoi(line.substr(sep + 1));
            } catch (...) {
                // skip corrupted line
            }
        }
    }
    inFile.close();

    for (int64_t wId : winnerIds) {
        for (const auto& p : players) {
            if (p.userId == wId) {
                scores[p.name] += 10;
            }
        }
    }

    std::ofstream outFile("data/leaderboard.txt");
    for (const auto& entry : scores) {
        outFile << entry.first << "|" << entry.second << "\n";
    }
    outFile.close();

    if (winCallback) {
        std::vector<std::pair<int64_t, std::string>> winners;
        for (int64_t wId : winnerIds) {
            for (const auto& p : players) {
                if (p.userId == wId && p.cluesGiven > 0) {
                    winners.push_back({p.userId, p.name});
                }
            }
        }
        winCallback(winners);
    }
}

std::string GameEngine::getLeaderboardText() const {
    std::ifstream inFile("data/leaderboard.txt");
    if (!inFile.is_open()) {
        return tr("lb_empty");
    }

    std::vector<std::pair<std::string, int>> entries;
    std::string line;
    while (std::getline(inFile, line)) {
        size_t sep = line.find('|');
        if (sep != std::string::npos) {
            try {
                entries.push_back({line.substr(0, sep), std::stoi(line.substr(sep + 1))});
            } catch (...) {
            }
        }
    }
    inFile.close();

    if (entries.empty()) {
        return tr("lb_empty");
    }

    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return a.second > b.second;
    });

    std::ostringstream oss;
    oss << tr("lb_title") << "\n";
    for (size_t i = 0; i < entries.size(); ++i) {
        oss << (i == 0 ? "🥇" : i == 1 ? "🥈" : i == 2 ? "🥉" : "▫️") << " " << (i + 1) << ". "
            << entries[i].first << " - " << entries[i].second << " pts\n";
    }
    return oss.str();
}

// ------------------------------------------------------- money / shop

void GameEngine::setWinCallback(std::function<void(const std::vector<std::pair<int64_t, std::string>>&)> cb) {
    winCallback = std::move(cb);
}

bool GameEngine::isAlivePlayer(int64_t userId) const {
    for (const auto& p : players) {
        if (p.userId == userId && p.alive) {
            return true;
        }
    }
    return false;
}

bool GameEngine::isCitizenPlayer(int64_t userId) const {
    for (const auto& p : players) {
        if (p.userId == userId && p.role == PlayerRole::CITIZEN) {
            return true;
        }
    }
    return false;
}

std::string GameEngine::revealCitizenWord() const {
    return citizenWord;
}

std::string GameEngine::revealWordHint() const {
    if (citizenWord.empty()) {
        return "";
    }
    // count letters as UTF-8 characters (spaces excluded), take the first character whole
    size_t firstLen = 1;
    unsigned char lead = static_cast<unsigned char>(citizenWord[0]);
    if (lead >= 0xF0) {
        firstLen = 4;
    } else if (lead >= 0xE0) {
        firstLen = 3;
    } else if (lead >= 0xC0) {
        firstLen = 2;
    }
    int letters = 0;
    for (unsigned char ch : citizenWord) {
        if ((ch & 0xC0) != 0x80 && ch != ' ') {
            ++letters;
        }
    }
    return tr("hint_letter", {{"first", citizenWord.substr(0, firstLen)}, {"count", std::to_string(letters)}});
}

std::string GameEngine::pickInnocentName(int64_t buyerId) const {
    std::vector<std::string> names;
    for (const auto& p : players) {
        if (p.alive && p.role == PlayerRole::CITIZEN && p.userId != buyerId) {
            names.push_back(p.name);
        }
    }
    if (names.empty()) {
        return "";
    }
    std::random_device rd;
    return names[rd() % names.size()];
}
