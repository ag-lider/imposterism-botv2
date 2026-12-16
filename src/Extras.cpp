#include "Extras.h"
#include "BotStore.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <curl/curl.h>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <filesystem>
#include <tgbot/tgbot.h>
#include <netinet/in.h>
#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <random>
#include <sstream>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using json = nlohmann::json;

namespace X {
namespace {

std::string g_token;
std::string g_bot;
BotStore* g_store = nullptr;

size_t collect(char* d, size_t s, size_t n, void* out) {
    static_cast<std::string*>(out)->append(d, s * n);
    return s * n;
}

// one Bot API call with a JSON body; returns {} on failure
json tg(const std::string& method, const json& body) {
    CURL* c = curl_easy_init();
    if (!c) {
        return json::object();
    }
    std::string url = "https://api.telegram.org/bot" + g_token + "/" + method;
    std::string data = body.dump(), reply;
    curl_slist* h = curl_slist_append(nullptr, "Content-Type: application/json");
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, data.c_str());
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &reply);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_perform(c);
    curl_slist_free_all(h);
    curl_easy_cleanup(c);
    json r = json::parse(reply, nullptr, false);
    return r.is_object() ? r : json::object();
}

// ------------------------------------------------ Telegram login check
std::string hmac(const std::string& key, const std::string& msg) {
    unsigned char out[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()),
         reinterpret_cast<const unsigned char*>(msg.data()), msg.size(), out, &len);
    return std::string(reinterpret_cast<char*>(out), len);
}

std::string urlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            o += static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else {
            o += s[i] == '+' ? ' ' : s[i];
        }
    }
    return o;
}

// checks the signature Telegram puts on every mini app launch
bool login(const std::string& initData, int64_t& id, std::string& name) {
    std::map<std::string, std::string> f;
    std::istringstream in(initData);
    std::string part;
    while (std::getline(in, part, '&')) {
        size_t eq = part.find('=');
        if (eq != std::string::npos) {
            f[part.substr(0, eq)] = urlDecode(part.substr(eq + 1));
        }
    }
    std::string hash = f["hash"];
    f.erase("hash");
    std::string check;
    for (const auto& kv : f) {
        check += (check.empty() ? "" : "\n") + kv.first + "=" + kv.second;
    }
    std::string mac = hmac(hmac("WebAppData", g_token), check), hex;
    static const char* digits = "0123456789abcdef";
    for (unsigned char c : mac) {
        hex += digits[c >> 4];
        hex += digits[c & 15];
    }
    if (hex != hash || std::time(nullptr) - std::atoll(f["auth_date"].c_str()) > 86400) {
        return false;
    }
    json u = json::parse(f["user"], nullptr, false);
    if (!u.is_object() || !u.contains("id")) {
        return false;
    }
    id = u["id"].get<int64_t>();
    name = u.value("first_name", "Player");
    return true;
}

// ------------------------------------------------ profiles (data/players.txt)
struct Profile {
    std::string name = "Player";
    int xp = 0, wins = 0;
    long day = 0;
    int games = 0, dayWins = 0, claimed = 0;   // today only; claimed is one bit per reward
};
std::map<int64_t, Profile> players;
std::map<int64_t, std::time_t> seen;
std::mutex playerMutex;

void loadPlayers() {
    std::ifstream f("data/players.txt");
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream in(line);
        long long id = 0;
        Profile p;
        char sep;
        if (in >> id >> sep >> p.xp >> sep >> p.wins >> sep >> p.day >> sep >> p.games >> sep >> p.dayWins >> sep >>
            p.claimed >> sep) {
            std::getline(in, p.name);
            players[id] = p;
        }
    }
}

void savePlayers() {
    std::error_code ec;
    std::filesystem::create_directories("data", ec);
    {
        std::ofstream out("data/players.txt.tmp");
        for (const auto& e : players) {
            const Profile& p = e.second;
            out << e.first << "|" << p.xp << "|" << p.wins << "|" << p.day << "|" << p.games << "|" << p.dayWins << "|"
                << p.claimed << "|" << p.name << "\n";
        }
    }
    std::filesystem::rename("data/players.txt.tmp", "data/players.txt", ec);
}

struct Task { const char* title; int need; bool wins; int reward; };
const Task TASKS[] = {{"Daily gift", 0, false, 10}, {"Play 3 games", 3, false, 10},
                      {"Win 1 game", 1, true, 10}, {"Win 3 games", 3, true, 20}};

// profile, tasks and rating requests
json social(const std::string& a, const json& q, int64_t uid, std::string name) {
    for (char& c : name) {
        if (c == '|' || c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    std::lock_guard<std::mutex> lock(playerMutex);
    std::time_t now = std::time(nullptr);
    long today = static_cast<long>((now + 5 * 3600) / 86400);   // Tashkent day
    seen[uid] = now;
    Profile& p = players[uid];
    p.name = name;
    if (p.day != today) {
        p.day = today;
        p.games = p.dayWins = p.claimed = 0;
    }
    if (a == "result" && p.games < 20) {   // results come from the phone, so they are capped per day
        bool won = q.value("won", false);
        ++p.games;
        p.xp += won ? 20 : 5;
        if (won) {
            ++p.wins;
            ++p.dayWins;
        }
        savePlayers();
    } else if (a == "claim") {
        int i = q.value("task", -1);
        if (i >= 0 && i < 4 && !(p.claimed & (1 << i)) && (TASKS[i].wins ? p.dayWins : p.games) >= TASKS[i].need) {
            p.claimed |= 1 << i;
            g_store->addMoney(uid, name, TASKS[i].reward);
            savePlayers();
        }
    } else if (a == "top") {
        std::vector<const Profile*> all;
        for (const auto& e : players) {
            if (e.second.xp > 0) {
                all.push_back(&e.second);
            }
        }
        std::sort(all.begin(), all.end(), [](const Profile* x, const Profile* y) { return x->xp > y->xp; });
        json top = json::array();
        for (size_t i = 0; i < all.size() && i < 20; ++i) {
            top.push_back({{"name", all[i]->name}, {"xp", all[i]->xp}, {"wins", all[i]->wins}});
        }
        return {{"top", top}};
    }
    int online = 0;
    for (const auto& s : seen) {
        online += now - s.second < 70 ? 1 : 0;
    }
    json tasks = json::array();
    for (int i = 0; i < 4; ++i) {
        int have = TASKS[i].wins ? p.dayWins : p.games;
        tasks.push_back({{"title", TASKS[i].title}, {"reward", TASKS[i].reward}, {"need", TASKS[i].need},
                         {"have", std::min(have, TASKS[i].need)}, {"done", (p.claimed & (1 << i)) != 0}});
    }
    return {{"name", p.name}, {"xp", p.xp}, {"wins", p.wins}, {"online", online}, {"tasks", tasks},
            {"coins", g_store->balance(uid)}, {"bot", g_bot}};
}

// ------------------------------------------------ online rooms (kept in memory)
struct Room {
    std::string game;
    int64_t id[2] = {0, 0};
    std::string name[2];
    std::vector<json> moves;   // {"p":0|1,"m":...}
    bool open = false;         // waiting for a random opponent
    bool closed = false;
    int seed = 0;
    int base = 0, inc = 0;   // clock in seconds, base 0 = no limit
    long long start = 0;     // when the second player joined (ms)
    long long lastMove = 0;
    long long left[2] = {0, 0};
    std::time_t touched = 0;
};
std::map<std::string, Room> rooms;
std::mutex roomMutex;
std::mt19937 rng{std::random_device{}()};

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

long long nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void startClock(Room& r) {
    r.start = r.lastMove = nowMs();
    r.left[0] = r.left[1] = r.base * 1000LL;
}

json view(const std::string& code, const Room& r, int me) {
    return {{"room", code}, {"game", r.game}, {"me", me}, {"seed", r.seed}, {"ready", r.id[1] != 0},
            {"opponent", r.name[1 - me]}, {"closed", r.closed}, {"base", r.base}, {"inc", r.inc},
            {"start", r.start}, {"now", nowMs()}};
}

const std::map<std::string, int> THEMES = {{"theme_gold", 10}, {"theme_neon", 15}};

json api(const json& q) {
    int64_t uid = 0;
    std::string name;
    if (!login(q.value("initData", ""), uid, name)) {
        return {{"error", "auth"}};
    }
    std::string a = q.value("action", "");
    auto me = [&] {
        json themes = json::array();
        for (const auto& th : THEMES) {
            if (g_store->owns(uid, th.first)) {
                themes.push_back(th.first);
            }
        }
        json ps = json::array();
        for (const auto& p : packs()) {
            ps.push_back({{"d", p.diamonds}, {"s", p.stars}});
        }
        json out = social("me", q, uid, name);
        out.update({{"diamonds", g_store->diamonds(uid)}, {"themes", themes}, {"packs", ps}});
        return out;
    };
    if (a == "result" || a == "claim" || a == "top") {
        json out = social(a, q, uid, name);
        if (a != "top") {
            out.update(me());
        }
        return out;
    }
    if (a == "me") {
        return me();
    }
    if (a == "buy") {
        std::string link = invoiceLink(uid, q.value("pack", -1));
        return link.empty() ? json{{"error", "pay"}} : json{{"link", link}};
    }
    if (a == "spend") {
        std::string what = q.value("what", "");
        if (THEMES.count(what) && g_store->owns(uid, what)) {
            return me();
        }
        int cost = what == "hint" ? 1 : THEMES.count(what) ? THEMES.at(what) : 0;
        if (!g_store->spendDiamonds(uid, cost)) {
            return {{"error", "gems"}};
        }
        if (THEMES.count(what)) {
            g_store->giveItem(uid, what);
        }
        return me();
    }

    std::lock_guard<std::mutex> lock(roomMutex);
    std::time_t now = std::time(nullptr);
    for (auto it = rooms.begin(); it != rooms.end();) {
        it = now - it->second.touched > 1800 ? rooms.erase(it) : std::next(it);
    }
    if (a == "quick" || a == "create") {
        int base = std::max(0, std::min(3600, q.value("base", 0)));
        int inc = std::max(0, std::min(60, q.value("inc", 0)));
        std::string game = q.value("game", "");
        if (game != "chess" && game != "checkers" && game != "c4" && game != "ttt") {
            return {{"error", "game"}};
        }
        if (a == "quick") {
            for (auto& e : rooms) {
                Room& r = e.second;
                if (r.open && !r.closed && r.game == game && r.id[0] != uid && now - r.touched < 10 &&
                    r.base == base && r.inc == inc) {
                    r.open = false;
                    r.id[1] = uid;
                    r.name[1] = name;
                    r.touched = now;
                    startClock(r);
                    return view(e.first, r, 1);
                }
            }
        }
        if (rooms.size() >= 500) {
            return {{"error", "busy"}};
        }
        std::string code = newCode();
        Room& r = rooms[code];
        r.game = game;
        r.base = base;
        r.inc = inc;
        r.id[0] = uid;
        r.name[0] = name;
        r.open = a == "quick";
        r.seed = static_cast<int>(rng() % 1000000);
        r.touched = now;
        return view(code, r, 0);
    }

    std::string code = q.value("room", "");
    std::transform(code.begin(), code.end(), code.begin(), ::toupper);
    auto it = rooms.find(code);
    if (it == rooms.end()) {
        return {{"error", "noroom"}};
    }
    Room& r = it->second;
    if (a == "join") {
        if (r.closed || r.id[1] != 0 || r.id[0] == uid) {
            return {{"error", "noroom"}};
        }
        r.open = false;
        r.id[1] = uid;
        r.name[1] = name;
        r.touched = now;
        startClock(r);
        return view(code, r, 1);
    }
    int p = r.id[0] == uid ? 0 : r.id[1] == uid ? 1 : -1;
    if (p < 0) {
        return {{"error", "noroom"}};
    }
    r.touched = now;
    if (a == "leave") {
        r.closed = true;
        return {{"ok", true}};
    }
    if (a == "move") {
        bool turnOk = static_cast<int>(r.moves.size() % 2) == p;
        if (r.id[1] == 0 || !turnOk || r.moves.size() >= 600 || !q.contains("move") || q["move"].dump().size() > 300) {
            return {{"error", "turn"}};
        }
        long long t = nowMs();
        if (r.base > 0) {
            if (t - r.lastMove > r.left[p]) {
                return {{"error", "time"}};
            }
            r.left[p] += r.inc * 1000LL - (t - r.lastMove);
        }
        r.lastMove = t;
        r.moves.push_back({{"p", p}, {"m", q["move"]}, {"t", t}});
        return {{"ok", true}, {"t", t}};
    }
    json out = view(code, r, p);
    size_t since = static_cast<size_t>(std::max(0, q.value("since", 0)));
    out["moves"] = json::array();
    for (size_t i = since; i < r.moves.size(); ++i) {
        out["moves"].push_back(r.moves[i]);
    }
    return out;
}

// ------------------------------------------------ tiny web server
std::atomic<int> clients{0};

void reply(int fd, const std::string& status, const std::string& type, const std::string& body) {
    std::string out = "HTTP/1.1 " + status + "\r\nContent-Type: " + type + "\r\nContent-Length: " +
                      std::to_string(body.size()) + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + body;
    size_t sent = 0;
    while (sent < out.size()) {
        ssize_t n = send(fd, out.data() + sent, out.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            break;
        }
        sent += static_cast<size_t>(n);
    }
}

void serve(int fd) {
    try {
        timeval tv{5, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        std::string req;
        char buf[4096];
        size_t head = std::string::npos, need = 0;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (req.size() < 20000 && std::chrono::steady_clock::now() < deadline) {
            ssize_t n = recv(fd, buf, sizeof buf, 0);
            if (n <= 0) {
                break;
            }
            req.append(buf, static_cast<size_t>(n));
            if (head == std::string::npos && (head = req.find("\r\n\r\n")) != std::string::npos) {
                std::string h = req.substr(0, head);
                std::transform(h.begin(), h.end(), h.begin(), ::tolower);
                size_t p = h.find("content-length:");
                need = p == std::string::npos ? 0 : std::min<size_t>(std::strtoul(h.c_str() + p + 15, nullptr, 10), 16000);
            }
            if (head != std::string::npos && req.size() >= head + 4 + need) {
                break;
            }
        }
        if (req.rfind("POST /api ", 0) == 0 && head != std::string::npos) {
            json q = json::parse(req.substr(head + 4), nullptr, false);
            json r = q.is_object() ? api(q) : json{{"error", "bad"}};
            reply(fd, "200 OK", "application/json", r.dump(-1, ' ', false, json::error_handler_t::replace));
        } else if (req.rfind("GET / ", 0) == 0 || req.rfind("GET /?", 0) == 0) {
            std::ifstream f("web/index.html");
            std::stringstream s;
            s << f.rdbuf();
            reply(fd, "200 OK", "text/html; charset=utf-8", s.str());
        } else {
            reply(fd, "404 Not Found", "text/plain", "not found");
        }
    } catch (const std::exception& e) {
        std::cerr << "web: " << e.what() << "\n";
    }
    close(fd);
    --clients;
}

void listenLoop(int port) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    if (s < 0 || bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || listen(s, 64) != 0) {
        std::cerr << "Web server could not start on port " << port << "\n";
        return;
    }
    std::cout << "Web server on port " << port << "\n";
    while (true) {
        int fd = accept(s, nullptr, nullptr);
        if (fd < 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        } else if (clients >= 100) {
            close(fd);
        } else {
            ++clients;
            std::thread(serve, fd).detach();
        }
    }
}

bool parseOrder(const std::string& payload, int64_t userId, long long stars, const std::string& currency, int& gems) {
    for (const auto& p : packs()) {
        if (currency == "XTR" && stars == p.stars &&
            payload == "gems:" + std::to_string(userId) + ":" + std::to_string(p.diamonds)) {
            gems = p.diamonds;
            return true;
        }
    }
    return false;
}

}  // namespace

// data/packs.txt: diamonds|stars
static std::mutex packMutex;
static std::vector<Pack>& packList() {
    static std::vector<Pack> list = [] {
        std::vector<Pack> v;
        std::ifstream f("data/packs.txt");
        int d = 0, st = 0;
        char sep = 0;
        while (f >> d >> sep >> st) {
            v.push_back({d, st});
        }
        if (v.empty()) {
            v = {{10, 45}, {50, 215}, {100, 430}};   // 1 diamond is about 1000 UZS
        }
        return v;
    }();
    return list;
}

std::vector<Pack> packs() {
    std::lock_guard<std::mutex> lock(packMutex);
    return packList();
}

bool setPack(int diamonds, int stars) {
    if (diamonds < 1 || diamonds > 100000 || stars < 0 || stars > 10000) {   // Telegram's invoice limit
        return false;
    }
    std::lock_guard<std::mutex> lock(packMutex);
    std::vector<Pack> v = packList();
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Pack& p) { return p.diamonds == diamonds; }), v.end());
    if (stars > 0) {
        v.push_back({diamonds, stars});
    }
    if (v.empty() || v.size() > 8) {
        return false;
    }
    std::sort(v.begin(), v.end(), [](const Pack& x, const Pack& y) { return x.diamonds < y.diamonds; });
    packList() = v;
    std::error_code ec;
    std::filesystem::create_directories("data", ec);
    std::ofstream out("data/packs.txt");
    for (const Pack& p : v) {
        out << p.diamonds << "|" << p.stars << "\n";
    }
    return true;
}

int gemPrice(const std::string& key) {
    static const std::map<std::string, int> m = {{"word", 5}, {"letter", 2}, {"detect", 3}, {"shield", 8}};
    auto it = m.find(key);
    return it == m.end() ? 0 : it->second;
}

std::string webUrl() {
    const char* u = std::getenv("WEBAPP_URL");
    if (u && *u) {
        return u;
    }
    const char* d = std::getenv("RAILWAY_PUBLIC_DOMAIN");
    return d && *d ? "https://" + std::string(d) + "/" : "";
}

void start(const std::string& token, const std::string& botName, BotStore& store) {
    g_bot = botName;
    loadPlayers();
    g_token = token;
    g_store = &store;
    const char* p = std::getenv("PORT");
    std::thread(listenLoop, p ? std::atoi(p) : 8080).detach();
}

std::string invoiceLink(int64_t userId, int pack) {
    if (pack < 0 || pack >= static_cast<int>(packs().size())) {
        return "";
    }
    const Pack k = packs()[static_cast<size_t>(pack)];
    std::string title = std::to_string(k.diamonds) + " Diamonds";
    json r = tg("createInvoiceLink",
                {{"title", title}, {"description", "Diamonds for Imposterism games"},
                 {"payload", "gems:" + std::to_string(userId) + ":" + std::to_string(k.diamonds)},
                 {"currency", "XTR"}, {"prices", json::array({{{"label", title}, {"amount", k.stars}}})}});
    return r.value("ok", false) ? r.value("result", "") : "";
}

bool validOrder(const std::string& payload, int64_t userId, long long stars, const std::string& currency) {
    int g = 0;
    return parseOrder(payload, userId, stars, currency, g);
}

int orderDiamonds(const std::string& payload, int64_t userId, long long stars, const std::string& currency) {
    int g = 0;
    parseOrder(payload, userId, stars, currency, g);
    return g;
}

bool refundStars(int64_t userId, const std::string& chargeId) {
    return tg("refundStarPayment", {{"user_id", userId}, {"telegram_payment_charge_id", chargeId}}).value("ok", false);
}

static const std::map<std::string, std::vector<std::string>> TEXT = {
    {"play", {"🕹 Play games", "🕹 O'yinlar", "🕹 Играть"}},
    {"diamonds", {"💎 Diamonds", "💎 Olmoslar", "💎 Алмазы"}},
    {"playintro", {"Chess, checkers and more. Play the bot or real people.", "Shaxmat, shashka va boshqalar. Bot yoki odamlarga qarshi o'ynang.", "Шахматы, шашки и другое. Играйте с ботом или людьми."}},
    {"nogames", {"Games are being set up. Try again soon.", "O'yinlar sozlanmoqda.", "Игры настраиваются."}},
    {"gemshop", {"💎 Diamond shop:", "💎 Olmos do'koni:", "💎 Алмазный магазин:"}},
    {"gemintro", {"Buy diamonds with Telegram Stars. See /terms", "Olmoslarni Telegram Stars bilan sotib oling. /terms", "Покупайте алмазы за Telegram Stars. /terms"}},
    {"shield", {"Shield (survive one vote)", "Qalqon (bir ovozdan omon qolish)", "Щит (пережить одно голосование)"}},
    {"nogems", {"Not enough 💎", "Olmos yetarli emas 💎", "Недостаточно 💎"}},
    {"terms", {"Diamonds are virtual items used only inside this bot. They have no cash value and cannot be withdrawn or transferred. Payment problems or refunds: /paysupport",
               "Olmoslar faqat shu bot ichida ishlatiladi. Ular pulga almashtirilmaydi. To'lov muammolari: /paysupport",
               "Алмазы используются только внутри бота и не обмениваются на деньги. Проблемы с оплатой: /paysupport"}},
    {"nolinks", {"links are not allowed here", "bu yerda havola yuborish mumkin emas", "ссылки здесь запрещены"}},
    {"noswear", {"watch your language", "so'kinish mumkin emas", "без мата"}},
    {"paysupport", {"Payment help, send your receipt to", "To'lov bo'yicha yordam:", "Помощь с оплатой:"}}};

static int column(int lang) { return lang == 1 || lang == 2 ? lang : 0; }

std::string t(int lang, const std::string& key) {
    auto it = TEXT.find(key);
    return it == TEXT.end() ? key : it->second[static_cast<size_t>(column(lang))];
}

bool is(const std::string& text, const std::string& key) {
    auto it = TEXT.find(key);
    return it != TEXT.end() && std::find(it->second.begin(), it->second.end(), text) != it->second.end();
}

std::string lore(int lang, const std::string& kind) {
    static const std::map<std::string, std::vector<std::vector<std::string>>> L = {
        {"story", {{"📜 THE CITY OF ONE WORD\nLong ago every citizen of Lexora shared one Word, and the Word kept the city lights on. Then came the Masks: Spies who carry a twisted copy, and Mr. White, who has no word at all. Each night they sit among you. Find them before the lights go out."},
                   {"📜 BIR SO'Z SHAHRI\nBir zamonlar Leksora ahli bitta So'zni bilardi va shu So'z shahar chiroqlarini yoqib turardi. Keyin Niqoblilar keldi: so'zning soxtasini tutgan Ayg'oqchilar va hech qanday so'zi yo'q Mr. White. Chiroqlar o'chmasidan ularni toping."},
                   {"📜 ГОРОД ОДНОГО СЛОВА\nКогда-то все жители Лексоры знали одно Слово, и оно питало огни города. Потом пришли Маски: шпионы с искажённой копией и Mr. White без слова вовсе. Найдите их, пока огни не погасли."}}},
        {"start", {{"🌒 Night falls on Lexora. Someone at this table is wearing a mask.", "🕯 The old clock strikes thirteen. The Word has been stolen again.", "🌫 Fog rolls in from the harbor. A stranger took a seat among you.", "🦉 The Keeper whispers: 'One of you learned the Word yesterday.'", "⚡ The city lights flicker. An impostor is breathing nearby."},
                   {"🌒 Leksoraga tun tushdi. Davradagi kimdir niqob taqqan.", "🕯 Eski soat o'n uch marta bong urdi. So'z yana o'g'irlandi.", "🌫 Bandargohdan tuman keldi. Orangizga begona qo'shildi."},
                   {"🌒 Ночь опускается на Лексору. Кто-то за столом в маске.", "🕯 Старые часы бьют тринадцать. Слово снова украдено.", "🌫 Из гавани ползёт туман. Среди вас чужак."}}},
        {"out", {{"🚪 The city gates close behind them. The fog grows thinner... or does it?", "🕯 One candle goes out. The Keeper writes another name in the book.", "🔔 A bell rings in the tower. The masks are watching."},
                 {"🚪 Shahar darvozasi ortidan yopildi. Tuman tarqaldimi?", "🕯 Bitta sham o'chdi. Qo'riqchi daftarga yana bir ism yozdi."},
                 {"🚪 Ворота закрылись за спиной. Туман рассеялся... или нет?", "🕯 Одна свеча погасла. Хранитель записал ещё одно имя."}}},
        {"end", {{"🌅 Dawn over Lexora. The Keeper seals this chapter.", "📖 Another tale for the city archive. Until the next night..."},
                 {"🌅 Leksorada tong otdi. Qo'riqchi bu bobni yopdi."},
                 {"🌅 Рассвет над Лексорой. Хранитель закрывает главу."}}}};
    auto it = L.find(kind);
    if (it == L.end()) {
        return "";
    }
    const auto& list = it->second[static_cast<size_t>(column(lang))];
    static std::mutex m;
    std::lock_guard<std::mutex> lock(m);
    return list[rng() % list.size()];
}

}  // namespace X

namespace X {

bool isJoinOrLeave(const std::shared_ptr<TgBot::Message>& m) {
    TgBot::Message copy = *m;
    nlohmann::json j = copy;
    return j.contains("new_chat_members") || j.contains("left_chat_member");
}

bool hasLink(const std::shared_ptr<TgBot::Message>& m) {
    TgBot::Message copy = *m;
    nlohmann::json j = copy;
    for (const char* key : {"entities", "caption_entities"}) {
        if (j.contains(key)) {
            for (const auto& e : j[key]) {
                std::string type = e.value("type", "");
                if (type == "url" || type == "text_link") {
                    return true;
                }
            }
        }
    }
    std::string s = m->text.value_or("") + " " + m->caption.value_or("");
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    return s.find("t.me/") != std::string::npos || s.find("http://") != std::string::npos ||
           s.find("https://") != std::string::npos;
}

// lower case (Latin and Cyrillic), apostrophes dropped, punctuation becomes a space
static std::string plain(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char a = static_cast<unsigned char>(s[i]);
        unsigned char b = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;
        if (a == 0xE2 && b == 0x80 && i + 2 < s.size()) {   // curly quotes
            i += 2;
        } else if (a == 0xCA && (b == 0xBB || b == 0xBC)) {
            ++i;
        } else if (a == 0xD0 && b >= 0x90 && b <= 0x9F) {
            o += '\xD0';
            o += static_cast<char>(b + 0x20);
            ++i;
        } else if (a == 0xD0 && b >= 0xA0 && b <= 0xAF) {
            o += '\xD1';
            o += static_cast<char>(b - 0x20);
            ++i;
        } else if (a == '\'' || a == '`') {
            continue;
        } else if (a < 128) {
            o += std::isalnum(a) ? static_cast<char>(std::tolower(a)) : ' ';
        } else {
            o += s[i];
        }
    }
    return o;
}

// built-in words/badwords.txt, then the owner's changes in data/badwords.txt ("-word" = allowed again)
static std::mutex wordMutex;
static std::string trimmed(std::string w) {
    while (!w.empty() && std::isspace(static_cast<unsigned char>(w.back()))) {
        w.pop_back();
    }
    return w;
}
static std::string entry(const std::string& raw) {   // "Word*" -> "word*", "" if unusable
    std::string w = trimmed(raw);
    bool prefix = !w.empty() && w.back() == '*';
    std::istringstream in(plain(prefix ? w.substr(0, w.size() - 1) : w));
    std::string one, extra;
    in >> one;
    if (one.empty() || (in >> extra)) {
        return "";
    }
    return prefix ? one + "*" : one;
}
static std::map<std::string, bool>& changes() {   // word -> added (true) or removed (false)
    static std::map<std::string, bool> m = [] {
        std::map<std::string, bool> v;
        std::ifstream f("data/badwords.txt");
        std::string line;
        while (std::getline(f, line)) {
            bool removed = !line.empty() && line[0] == '-';
            std::string w = entry(removed ? line.substr(1) : line);
            if (!w.empty()) {
                v[w] = !removed;
            }
        }
        return v;
    }();
    return m;
}

bool editBadWord(const std::string& word, bool add) {
    std::string w = entry(word);
    if (w.empty() || (w.back() == '*' && w.size() < 4)) {   // "a*" would mute everybody
        return false;
    }
    std::lock_guard<std::mutex> lock(wordMutex);
    changes()[w] = add;
    std::error_code ec;
    std::filesystem::create_directories("data", ec);
    std::ofstream out("data/badwords.txt");
    for (const auto& c : changes()) {
        out << (c.second ? "" : "-") << c.first << "\n";
    }
    return true;
}

std::string addedBadWords() {
    std::lock_guard<std::mutex> lock(wordMutex);
    std::string out;
    for (const auto& c : changes()) {
        if (c.second) {
            out += (out.empty() ? "" : ", ") + c.first;
        }
    }
    return out;
}

bool isBad(const std::string& text) {
    static const std::vector<std::string> base = [] {
        std::vector<std::string> v;
        std::ifstream f("words/badwords.txt");
        std::string line;
        while (std::getline(f, line)) {
            std::string w = line.empty() || line[0] == '#' ? "" : entry(line);
            if (!w.empty()) {
                v.push_back(w);
            }
        }
        return v;
    }();
    std::map<std::string, bool> list;
    {
        std::lock_guard<std::mutex> lock(wordMutex);
        list = changes();
    }
    for (const auto& w : base) {
        list.emplace(w, true);   // the owner's choice wins
    }
    std::istringstream in(plain(text));
    std::string word;
    while (in >> word) {
        for (const auto& bad : list) {
            const std::string& b = bad.first;
            if (bad.second && (b.back() == '*' ? word.compare(0, b.size() - 1, b, 0, b.size() - 1) == 0 : word == b)) {
                return true;
            }
        }
    }
    return false;
}

bool mute(int64_t chatId, int64_t userId, int minutes) {
    return tg("restrictChatMember", {{"chat_id", chatId}, {"user_id", userId},
                                     {"permissions", {{"can_send_messages", false}}},
                                     {"until_date", std::time(nullptr) + minutes * 60}})
        .value("ok", false);
}

}  // namespace X
