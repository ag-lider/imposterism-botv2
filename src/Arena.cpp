#include "Arena.h"
#include "BotStore.h"
#include "Extras.h"
#include "Referee.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <thread>

using json = nlohmann::json;

namespace arena {
namespace {

BotStore* g_store = nullptr;
std::string g_bot;
std::mutex mtx;                 // guards everything below
std::mt19937 rng{std::random_device{}()};

long long nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
long today() { return static_cast<long>((nowMs() / 1000 + 5 * 3600) / 86400); }   // Tashkent day
long thisWeek() { return (today() + 3) / 7; }                                      // weeks start on Monday

// ------------------------------------------------ saved data (data/arena.json)
// players: id -> {name,xp,wins,day,games,dayWins,claimed,frame}
json db = {{"players", json::object()}, {"week", 0}, {"points", json::object()}, {"pairs", json::array()},
           {"escrow", json::object()}, {"feed", json::array()}, {"winners", json::array()}};

void save() {
    std::error_code ec;
    std::filesystem::create_directories("data", ec);
    {
        std::ofstream out("data/arena.json.tmp");
        out << db.dump(-1, ' ', false, json::error_handler_t::replace);
    }
    std::filesystem::rename("data/arena.json.tmp", "data/arena.json", ec);
}

void load() {
    std::ifstream f("data/arena.json");
    if (f) {
        json j = json::parse(f, nullptr, false);
        if (j.is_object()) {
            db.update(j);
            return;
        }
    }
    std::ifstream old("data/players.txt");   // profiles from the previous version
    std::string line;
    while (std::getline(old, line)) {
        std::vector<std::string> v;
        size_t from = 0;
        for (int i = 0; i < 7; ++i) {
            size_t bar = line.find('|', from);
            if (bar == std::string::npos) {
                break;
            }
            v.push_back(line.substr(from, bar - from));
            from = bar + 1;
        }
        if (v.size() == 7) {
            db["players"][v[0]] = {{"xp", std::atoi(v[1].c_str())},  {"wins", std::atoi(v[2].c_str())},
                                   {"day", std::atol(v[3].c_str())}, {"games", std::atoi(v[4].c_str())},
                                   {"dayWins", std::atoi(v[5].c_str())}, {"claimed", std::atoi(v[6].c_str())},
                                   {"name", line.substr(from)}};
        }
    }
}

json& profile(int64_t uid, const std::string& name = "") {
    json& p = db["players"][std::to_string(uid)];
    if (!p.is_object()) {
        p = json::object();
    }
    for (const char* k : {"xp", "wins", "games", "dayWins", "claimed", "day"}) {
        if (!p.contains(k)) {
            p[k] = 0;
        }
    }
    if (!name.empty()) {
        p["name"] = name;
    }
    if (p["day"].get<long>() != today()) {
        p["day"] = today();
        p["games"] = p["dayWins"] = p["claimed"] = 0;
    }
    return p;
}

void addGame(int64_t uid, bool won) {
    json& p = profile(uid);
    if (p["games"].get<int>() >= 30) {
        return;
    }
    p["games"] = p["games"].get<int>() + 1;
    p["xp"] = p["xp"].get<int>() + (won ? 20 : 5);
    if (won) {
        p["wins"] = p["wins"].get<int>() + 1;
        p["dayWins"] = p["dayWins"].get<int>() + 1;
    }
}

// ------------------------------------------------ shop
struct Item { const char* id; const char* kind; const char* cur; int price; };
const Item SHOP[] = {
    {"theme_gold", "board", "gems", 10},    {"theme_neon", "board", "gems", 15},   {"theme_forest", "board", "coins", 300},
    {"theme_rose", "board", "coins", 500},  {"frame_silver", "frame", "coins", 200}, {"frame_gold", "frame", "coins", 800},
    {"frame_fire", "frame", "gems", 12},    {"premium", "perk", "gems", 30},       {"mentor", "perk", "gems", 25},
    {"emoji_fun", "perk", "coins", 150},    {"fx_stars", "effect", "coins", 250},  {"fx_gems", "effect", "gems", 8}};

const Item* item(const std::string& id) {
    for (const Item& i : SHOP) {
        if (id == i.id) {
            return &i;
        }
    }
    return nullptr;
}

// ------------------------------------------------ rooms
struct Room {
    std::string game, why;
    int64_t id[2] = {0, 0};
    std::string name[2];
    bool open = false;          // listed in the lobby
    int base = 0, inc = 0, stake = 0, rules = 4;
    long long start = 0, lastMove = 0, left[2] = {0, 0}, seen[2] = {0, 0}, overAt = 0;
    int winner = -2;            // -2 playing, -1 draw, -3 cancelled
    ref::State board;
    std::vector<json> moves, events;
    bool chat = false, voice = false;
    int chatAsk = -1, voiceAsk = -1, chatTries[2] = {0, 0}, voiceTries[2] = {0, 0};
    long long lastEvent[2] = {0, 0};
};
std::map<std::string, Room> rooms;

std::string newCode() {
    static const char* a = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
    std::string c;
    do {
        c.clear();
        for (int i = 0; i < 5; ++i) {
            c += a[rng() % 31];
        }
    } while (rooms.count(c));
    return c;
}

// wagers taken but not yet paid out are written down, so a restart can give them back
void hold(int64_t uid, int amount) {
    std::string k = std::to_string(uid);
    int now = db["escrow"].value(k, 0) + amount;
    if (now > 0) {
        db["escrow"][k] = now;
    } else {
        db["escrow"].erase(k);
    }
}

bool takeStake(int64_t uid, int stake) {
    if (stake == 0) {
        return true;
    }
    if (!g_store->spend(uid, stake)) {
        return false;
    }
    hold(uid, stake);
    save();
    return true;
}

void finish(Room& r, int winner, const std::string& why) {
    if (r.winner != -2) {
        return;
    }
    r.winner = winner;
    r.why = why;
    r.overAt = nowMs();
    r.open = false;
    int s = r.stake;
    for (int p = 0; p < 2; ++p) {
        if (r.id[p] == 0 || s == 0) {
            continue;
        }
        // winner: 1.8 x stake, loser keeps 10%, draw or cancel: everything back
        int pay = winner < 0 ? s : winner == p ? s * 18 / 10 : s / 10;
        hold(r.id[p], -s);
        g_store->addMoney(r.id[p], r.name[p], pay);
    }
    if (winner >= 0 && r.start) {
        json entry = json::object();
        entry["name"] = r.name[winner];
        entry["game"] = r.game;
        entry["won"] = s * 18 / 10;
        db["feed"].insert(db["feed"].begin(), entry);
        while (db["feed"].size() > 12) {
            db["feed"].erase(db["feed"].size() - 1);
        }
    }
    if (winner != -3 && r.start) {
        addGame(r.id[0], winner == 0);
        addGame(r.id[1], winner == 1);
        // season points: real games only, and each pair of players once a day
        std::string pair = std::to_string(today()) + ":" + std::to_string(std::min(r.id[0], r.id[1])) + ":" +
                           std::to_string(std::max(r.id[0], r.id[1]));
        bool counted = std::find(db["pairs"].begin(), db["pairs"].end(), pair) != db["pairs"].end();
        if (!counted && r.moves.size() >= (r.game == "ttt" ? 5u : r.game == "c4" ? 7u : 10u)) {
            db["pairs"].push_back(pair);
            for (int p = 0; p < 2; ++p) {
                std::string k = std::to_string(r.id[p]);
                int pts = winner == p ? 3 : winner == -1 ? 1 : 0;
                db["points"][k] = db["points"].value(k, 0) + pts;
            }
        }
    }
    save();
}

// someone gave up or disappeared: before both have moved it just cancels
void abandon(Room& r, int p, const std::string& why) {
    if (!r.start) {
        finish(r, -3, "cancelled");
    } else {
        finish(r, r.moves.size() < 2 ? -3 : 1 - p, r.moves.size() < 2 ? "cancelled" : why);
    }
}

void check(Room& r) {
    long long now = nowMs();
    if (r.winner != -2) {
        return;
    }
    if (!r.start) {
        if (now - r.seen[0] > 90000) {
            finish(r, -3, "cancelled");
        }
        return;
    }
    int turn = static_cast<int>(r.moves.size() % 2);
    if (r.base && now - r.lastMove > r.left[turn]) {
        finish(r, 1 - turn, "time");
        return;
    }
    for (int p = 0; p < 2; ++p) {
        if (now - r.seen[p] > 90000) {
            abandon(r, p, "left");
            return;
        }
    }
}

void endSeason() {
    long w = thisWeek();
    if (db.value("week", 0L) == w) {
        return;
    }
    std::vector<std::pair<int, std::string>> top;
    for (auto& e : db["points"].items()) {
        if (e.value().get<int>() >= 9) {   // at least three wins
            top.push_back({e.value().get<int>(), e.key()});
        }
    }
    std::sort(top.rbegin(), top.rend());
    const int prize[3] = {15, 10, 5};
    db["winners"] = json::array();
    std::vector<std::pair<int64_t, std::string>> notes;
    for (size_t i = 0; i < top.size() && i < 3; ++i) {
        int64_t uid = std::atoll(top[i].second.c_str());
        g_store->addDiamonds(uid, prize[i]);
        db["winners"].push_back({{"name", profile(uid).value("name", "Player")}, {"prize", prize[i]}});
        notes.push_back({uid, "🏆 Season over! You finished #" + std::to_string(i + 1) + " and won " +
                                  std::to_string(prize[i]) + " 💎"});
    }
    db["week"] = w;
    db["points"] = json::object();
    db["pairs"] = json::array();
    save();
    std::thread([notes] {
        for (const auto& n : notes) {
            X::notify(n.first, n.second);
        }
    }).detach();
}

json card(int64_t uid, const std::string& name) {
    json& p = profile(uid);
    return {{"name", name}, {"frame", p.value("frame", "")}, {"premium", g_store->owns(uid, "premium")},
            {"level", 1 + p["xp"].get<int>() / 100}};
}

json view(const std::string& code, Room& r, int me, const json& q) {
    json out = {{"room", code}, {"game", r.game}, {"me", me}, {"ready", r.start != 0}, {"base", r.base}, {"inc", r.inc},
                {"stake", r.stake}, {"rules", r.rules}, {"start", r.start}, {"now", nowMs()}, {"winner", r.winner}, {"why", r.why},
                {"chat", r.chat}, {"voice", r.voice}, {"chatAsk", r.chatAsk}, {"voiceAsk", r.voiceAsk},
                {"chatLeft", 3 - r.chatTries[me]}, {"voiceLeft", 3 - r.voiceTries[me]}, {"coins", g_store->balance(r.id[me])}};
    json players = json::array();
    for (int p = 0; p < 2; ++p) {
        players.push_back(r.id[p] ? card(r.id[p], r.name[p]) : json(nullptr));
    }
    out["players"] = players;
    out["moves"] = json::array();
    out["events"] = json::array();
    size_t since = static_cast<size_t>(std::max(0, q.value("since", 0)));
    for (size_t i = since; i < r.moves.size(); ++i) {
        out["moves"].push_back(r.moves[i]);
    }
    size_t esince = static_cast<size_t>(std::max(0, q.value("esince", 0)));
    for (size_t i = esince; i < r.events.size(); ++i) {
        out["events"].push_back(r.events[i]);
    }
    return out;
}

void join(Room& r, int64_t uid, const std::string& name) {
    r.open = false;
    r.id[1] = uid;
    r.name[1] = name;
    r.start = r.lastMove = r.seen[0] = r.seen[1] = nowMs();
    r.left[0] = r.left[1] = r.base * 1000LL;
}

// one room per player: entering a new one ends the old one
void leaveOthers(int64_t uid) {
    for (auto& e : rooms) {
        for (int p = 0; p < 2; ++p) {
            if (e.second.id[p] == uid && e.second.winner == -2) {
                abandon(e.second, p, "left");
            }
        }
    }
}

json enter(const json& q, int64_t uid, const std::string& name) {
    std::string a = q.value("action", "");
    int base = std::max(0, std::min(3600, q.value("base", 0)));
    int inc = std::max(0, std::min(60, q.value("inc", 0)));
    int stake = q.value("stake", 0);
    std::string game = q.value("game", "");
    int rules = game == "checkers" ? q.value("rules", 4) & 63 : 4;
    if (game != "chess" && game != "checkers" && game != "c4" && game != "ttt") {
        return {{"error", "game"}};
    }
    if (stake != 0 && stake != 10 && stake != 20 && stake != 50 && stake != 100 && stake != 500) {
        return {{"error", "stake"}};
    }
    leaveOthers(uid);
    if (g_store->balance(uid) < stake) {
        return {{"error", "coins"}};
    }
    if (a == "quick") {
        for (auto& e : rooms) {
            Room& r = e.second;
            if (r.open && r.winner == -2 && r.game == game && r.id[0] != uid && r.base == base && r.inc == inc &&
                r.stake == stake && r.rules == rules && nowMs() - r.seen[0] < 15000) {
                if (!takeStake(uid, stake)) {
                    return {{"error", "coins"}};
                }
                join(r, uid, name);
                return view(e.first, r, 1, q);
            }
        }
    }
    if (rooms.size() >= 500 || !takeStake(uid, stake)) {
        return {{"error", "busy"}};
    }
    std::string code = newCode();
    Room& r = rooms[code];
    r.game = game;
    r.id[0] = uid;
    r.name[0] = name;
    r.base = base;
    r.inc = inc;
    r.stake = stake;
    r.rules = rules;
    r.open = a == "quick";
    r.seen[0] = nowMs();
    r.board = ref::start(game, rules);
    return view(code, r, 0, q);
}

json move(Room& r, int p, const json& j) {
    if (!r.start || r.winner != -2 || static_cast<int>(r.moves.size() % 2) != p || !j.is_object() || r.moves.size() >= 600) {
        return {{"error", "turn"}};
    }
    ref::Move m;
    m.from = j.value("from", -1);
    m.to = j.value("to", -1);
    m.path = j.value("path", std::vector<int>());
    std::string promo = j.value("promo", "");
    m.promo = promo.empty() ? 0 : promo[0];
    if (!ref::play(r.board, m)) {
        return {{"error", "illegal"}};
    }
    long long t = nowMs();
    if (r.base) {
        r.left[p] += r.inc * 1000LL - (t - r.lastMove);
    }
    r.lastMove = t;
    r.moves.push_back({{"p", p}, {"m", j}, {"t", t}});
    int res = ref::result(r.board);
    if (res != -2) {
        finish(r, res, res == -1 ? "draw" : r.game == "chess" ? "mate" : "");
    }
    return {{"ok", true}, {"t", t}};
}

// emojis, chat and voice
json event(Room& r, int p, const json& q) {
    std::string k = q.value("k", ""), v = q.value("v", "");
    long long now = nowMs();
    if (!r.start || r.events.size() >= 500) {
        return {{"error", "no"}};
    }
    auto push = [&](const std::string& kind, const std::string& value) {
        r.events.push_back({{"p", p}, {"k", kind}, {"v", value}});
        return json{{"ok", true}};
    };
    if (k == "emoji") {
        if (now - r.lastEvent[p] < 1200 || v.empty() || v.size() > 16 || v.find('<') != std::string::npos) {
            return {{"error", "slow"}};
        }
        r.lastEvent[p] = now;
        return push(k, v);
    }
    for (int voice = 0; voice < 2; ++voice) {
        const std::string n = voice ? "voice" : "chat";
        bool& on = voice ? r.voice : r.chat;
        int& ask = voice ? r.voiceAsk : r.chatAsk;
        int* tries = voice ? r.voiceTries : r.chatTries;
        if (k == n + "Ask") {
            if (on || ask != -1 || tries[p] >= 3) {
                return {{"error", "no"}};
            }
            ++tries[p];
            ask = p;
            return push(k, "");
        }
        if ((k == n + "Yes" || k == n + "No") && ask == 1 - p) {
            on = k == n + "Yes";
            ask = -1;
            return push(k, "");
        }
    }
    if (k == "msg") {
        if (!r.chat || now - r.lastEvent[p] < 700 || v.empty() || v.size() > 300) {
            return {{"error", "no"}};
        }
        if (X::isBad(v) || v.find("t.me/") != std::string::npos || v.find("http") != std::string::npos ||
            v.find("www.") != std::string::npos) {
            return {{"error", "rude"}};
        }
        r.lastEvent[p] = now;
        return push(k, v);
    }
    if ((k == "offer" || k == "answer" || k == "hang") && r.voice && v.size() <= 12000) {
        if (k == "hang") {
            r.voice = false;
        }
        return push(k, v);
    }
    return {{"error", "no"}};
}

json me(int64_t uid, const std::string& name) {
    json& p = profile(uid, name);
    struct Task { const char* title; int need; const char* count; int reward; };
    static const Task TASKS[] = {{"Daily gift", 0, "games", 10}, {"Play 3 games", 3, "games", 10},
                                 {"Win 1 game", 1, "dayWins", 10}, {"Win 3 games", 3, "dayWins", 20}};
    long last = p.value("last", 0L);
    int streak = last >= today() - 1 ? p.value("streak", 0) : 0;
    int gift = 10 + 5 * std::min(last == today() ? streak - 1 : streak, 6);
    json tasks = json::array();
    for (int i = 0; i < 4; ++i) {
        tasks.push_back({{"title", TASKS[i].title}, {"reward", i == 0 ? gift : TASKS[i].reward}, {"need", TASKS[i].need},
                         {"have", std::min(p[TASKS[i].count].get<int>(), TASKS[i].need)},
                         {"done", (p["claimed"].get<int>() & (1 << i)) != 0}});
    }
    json shop = json::array();
    for (const Item& i : SHOP) {
        shop.push_back({{"id", i.id}, {"kind", i.kind}, {"cur", i.cur}, {"price", i.price}, {"owned", g_store->owns(uid, i.id)}});
    }
    json packs = json::array();
    for (const auto& k : X::packs()) {
        packs.push_back({{"d", k.diamonds}, {"s", k.stars}});
    }
    json ice = json::array({{{"urls", "stun:stun.l.google.com:19302"}}});
    const char *url = std::getenv("TURN_URL"), *user = std::getenv("TURN_USER"), *pass = std::getenv("TURN_PASS");
    if (url && user && pass) {
        ice.push_back({{"urls", url}, {"username", user}, {"credential", pass}});
    }
    json lobby = json::array(), live = json::array();
    std::set<int64_t> online{uid};
    for (auto& e : rooms) {
        Room& r = e.second;
        if (r.winner != -2) {
            continue;
        }
        for (int i = 0; i < 2; ++i) {
            if (r.id[i] && nowMs() - r.seen[i] < 30000) {
                online.insert(r.id[i]);
            }
        }
        if (r.open && r.id[0] != uid && nowMs() - r.seen[0] < 15000 && lobby.size() < 30) {
            lobby.push_back({{"room", e.first}, {"game", r.game}, {"host", card(r.id[0], r.name[0])},
                             {"base", r.base}, {"inc", r.inc}, {"stake", r.stake}, {"rules", r.rules}});
        } else if (r.start && live.size() < 10) {
            live.push_back({{"game", r.game}, {"a", r.name[0]}, {"b", r.name[1]}, {"stake", r.stake}});
        }
    }
    static std::map<int64_t, long long> visitors;
    visitors[uid] = nowMs();
    for (const auto& v : visitors) {
        if (nowMs() - v.second < 30000) {
            online.insert(v.first);
        }
    }
    return {{"name", name}, {"xp", p["xp"]}, {"wins", p["wins"]}, {"frame", p.value("frame", "")}, {"tasks", tasks},
            {"coins", g_store->balance(uid)}, {"diamonds", g_store->diamonds(uid)}, {"shop", shop}, {"packs", packs},
            {"bot", g_bot}, {"ice", ice}, {"lobby", lobby}, {"live", live}, {"online", online.size()},
            {"feed", db["feed"]}, {"points", db["points"].value(std::to_string(uid), 0)}, {"streak", streak}, {"ends", (thisWeek() + 1) * 7 - 3 - today()}};
}

json rating() {
    std::vector<std::pair<int, std::string>> all;
    for (auto& e : db["players"].items()) {
        int pts = db["points"].value(e.key(), 0), xp = e.value().value("xp", 0);
        if (pts > 0 || xp > 0) {
            all.push_back({pts * 100000 + xp, e.key()});
        }
    }
    std::sort(all.rbegin(), all.rend());
    json top = json::array();
    for (size_t i = 0; i < all.size() && i < 20; ++i) {
        int64_t uid = std::atoll(all[i].second.c_str());
        json c = card(uid, db["players"][all[i].second].value("name", "Player"));
        c["points"] = db["points"].value(all[i].second, 0);
        c["xp"] = db["players"][all[i].second].value("xp", 0);
        top.push_back(c);
    }
    return {{"top", top}, {"winners", db["winners"]}};
}

}  // namespace

void start(BotStore& store, const std::string& botName) {
    g_store = &store;
    g_bot = botName;
    std::lock_guard<std::mutex> lock(mtx);
    load();
    for (auto& e : db["escrow"].items()) {
        store.addMoney(std::atoll(e.key().c_str()), "", e.value().get<int>());
    }
    db["escrow"] = json::object();
    if (db.value("week", 0L) == 0) {
        db["week"] = thisWeek();
    }
    save();
    std::thread([] {
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            tick();
        }
    }).detach();
}

void tick() {
    std::lock_guard<std::mutex> lock(mtx);
    endSeason();
    for (auto it = rooms.begin(); it != rooms.end();) {
        check(it->second);
        it = it->second.winner != -2 && nowMs() - it->second.overAt > 600000 ? rooms.erase(it) : std::next(it);
    }
}

json handle(const json& q, int64_t uid, const std::string& rawName) {
    size_t cut = std::min<size_t>(rawName.size(), 40);
    while (cut < rawName.size() && cut > 0 && (static_cast<unsigned char>(rawName[cut]) & 0xC0) == 0x80) {
        --cut;
    }
    std::string name = rawName.substr(0, cut);
    std::string a = q.value("action", "");
    std::lock_guard<std::mutex> lock(mtx);
    profile(uid, name);
    if (a == "me") {
        return me(uid, name);
    }
    if (a == "top") {
        return rating();
    }
    if (a == "result") {   // games against the bot: XP and daily tasks only
        addGame(uid, q.value("won", false));
        save();
        return me(uid, name);
    }
    if (a == "claim") {
        json info = me(uid, name);
        int i = q.value("task", -1);
        json& p = profile(uid);
        if (i >= 0 && i < 4 && !info["tasks"][i]["done"].get<bool>() && info["tasks"][i]["have"] >= info["tasks"][i]["need"]) {
            p["claimed"] = p["claimed"].get<int>() | (1 << i);
            g_store->addMoney(uid, name, info["tasks"][i]["reward"].get<int>());
            if (i == 0) {
                p["streak"] = info["streak"].get<int>() + 1;
                p["last"] = today();
            }
            save();
        }
        return me(uid, name);
    }
    if (a == "buy_item") {
        const Item* i = item(q.value("item", ""));
        if (!i) {
            return {{"error", "item"}};
        }
        if (!g_store->owns(uid, i->id)) {
            bool gems = std::string(i->cur) == "gems";
            if (gems ? !g_store->spendDiamonds(uid, i->price) : !g_store->spend(uid, i->price)) {
                return {{"error", gems ? "gems" : "coins"}};
            }
            g_store->giveItem(uid, i->id);
        }
        return me(uid, name);
    }
    if (a == "frame") {
        std::string f = q.value("item", "");
        if (f.empty() || (f.rfind("frame_", 0) == 0 && g_store->owns(uid, f))) {
            profile(uid)["frame"] = f;
            save();
        }
        return me(uid, name);
    }
    if (a == "hint") {
        return g_store->spendDiamonds(uid, 1) ? me(uid, name) : json{{"error", "gems"}};
    }
    if (a == "quick" || a == "create") {
        return enter(q, uid, name);
    }

    std::string code = q.value("room", "");
    std::transform(code.begin(), code.end(), code.begin(), ::toupper);
    auto it = rooms.find(code);
    if (it == rooms.end()) {
        return {{"error", "noroom"}};
    }
    Room& r = it->second;
    if (a == "peek") {
        return {{"game", r.game}, {"stake", r.stake}, {"rules", r.rules}, {"host", r.name[0]}};
    }
    int p = r.id[0] == uid ? 0 : r.id[1] == uid ? 1 : -1;
    if (a == "join") {
        if (p >= 0 || r.id[1] != 0 || r.winner != -2) {
            return {{"error", "noroom"}};
        }
        if (g_store->balance(uid) < r.stake) {
            return {{"error", "coins"}};
        }
        leaveOthers(uid);
        if (!takeStake(uid, r.stake)) {
            return {{"error", "coins"}};
        }
        join(r, uid, name);
        return view(code, r, 1, q);
    }
    if (p < 0) {
        return {{"error", "noroom"}};
    }
    check(r);
    r.seen[p] = nowMs();
    if (a == "leave" || a == "resign") {
        if (r.winner == -2) {
            abandon(r, p, a == "resign" ? "resign" : "left");
        }
        return view(code, r, p, q);
    }
    if (a == "move") {
        return move(r, p, q.value("move", json()));
    }
    if (a == "event") {
        return event(r, p, q);
    }
    return view(code, r, p, q);
}

}  // namespace arena
