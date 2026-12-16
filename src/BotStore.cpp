#include "BotStore.h"
#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>
#include <cctype>

static const int64_t OWNER_ID = 7175715917;   // @ag_lider

bool isMoneyKey(const std::string& key) {
    return key == "reward" || key == "longreward" || key == "longafter" || key.rfind("price_", 0) == 0;
}

static std::string cleanName(std::string s) {
    for (char& c : s) {
        if (c == '|' || c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    return s;
}

static void ensureDataDir() {
    std::error_code ec;
    std::filesystem::create_directories("data", ec);
}

const SettingDef* findSetting(const std::string& key) {
    static const std::vector<SettingDef> list = {
        {"lang", -1, 0, 6, 1},        {"category", 0, 0, 8, 1},
        {"lobby", 120, 30, 600, 30},  {"clue", 30, 15, 180, 15},
        {"discuss", 60, 15, 300, 15}, {"decide", 30, 15, 120, 15},
        {"vote", 30, 15, 180, 15},    {"guess", 30, 15, 120, 15},
        {"extra", 30, 10, 120, 10},   {"maxplayers", 10, 3, 10, 1},
        {"words", 3, 1, 5, 1},        {"hint", 25, 0, 100, 25},
        {"openvote", 1, 0, 1, 1},     {"anystart", 0, 0, 1, 1},
        {"fun", 1, 0, 1, 1},          {"shop", 1, 0, 1, 1},
        {"buynote", 0, 0, 1, 1},      {"reward", -1, 0, 50, 5},
        {"longreward", 20, 0, 50, 5}, {"longafter", 2, 1, 5, 1},
        {"price_word", -1, 10, 500, 10}, {"price_letter", -1, 10, 500, 10},
        {"price_detect", -1, 10, 500, 10},
        {"voterounds", 2, 1, 5, 1},  {"lore", 1, 0, 1, 1},
        {"antilink", 1, 0, 1, 1},     {"cleanjoin", 1, 0, 1, 1},
        {"badwords", 1, 0, 1, 1},     {"mutemin", 10, 5, 1440, 5}};
    for (const auto& d : list) {
        if (key == d.key) {
            return &d;
        }
    }
    return nullptr;
}

int BotStore::setting(int64_t chatId, const std::string& key) const {
    std::lock_guard<std::mutex> lock(mtx);
    if (isMoneyKey(key)) {
        chatId = 0;   // old per-group money values are ignored
    }
    auto chat = settings.find(chatId);
    if (chat != settings.end()) {
        auto v = chat->second.find(key);
        if (v != chat->second.end()) {
            return v->second;
        }
    }
    const SettingDef* d = findSetting(key);
    return d ? d->def : 0;
}

void BotStore::setSetting(int64_t chatId, const std::string& key, int value) {
    const SettingDef* d = findSetting(key);
    if (!d) {
        return;
    }
    std::lock_guard<std::mutex> lock(mtx);
    if (isMoneyKey(key)) {
        chatId = 0;
    }
    settings[chatId][key] = std::min(d->max, std::max(d->min, value));
    saveSettings();
}

void BotStore::resetSettings(int64_t chatId) {
    std::lock_guard<std::mutex> lock(mtx);
    auto& m = settings[chatId];
    for (auto it = m.begin(); it != m.end();) {
        it = (it->first == "lang") ? std::next(it) : m.erase(it);
    }
    roleSettings.erase(chatId);
    saveSettings();
    saveRoles();
}

int BotStore::groupPrice(int64_t, const std::string& item) const {
    return price(item);
}

int BotStore::winReward(int64_t) const {
    return reward();
}

void BotStore::saveSettings() const {
    ensureDataDir();
    std::ofstream out("data/settings.txt");
    for (const auto& chat : settings) {
        for (const auto& kv : chat.second) {
            out << chat.first << "|" << kv.first << "|" << kv.second << "\n";
        }
    }
}

const std::vector<ShopItem>& BotStore::items() {
    static const std::vector<ShopItem> list = {
        {"word",   "🔓 Reveal the secret word", 100},
        {"letter", "🔤 First letter + word length", 40},
        {"detect", "🕵️ Detector: a player who is NOT an impostor", 60}
    };
    return list;
}

BotStore::BotStore() : rewardPerWin(10), adminUsername("ag_lider"), adminId(OWNER_ID) {
    load();
}

void BotStore::load() {
    for (const auto& item : items()) {
        prices[item.key] = item.defaultPrice;
    }

    std::ifstream cfg("data/config.txt");
    std::string line;
    while (std::getline(cfg, line)) {
        size_t sep = line.find('|');
        if (sep == std::string::npos) {
            continue;
        }
        std::string key = line.substr(0, sep);
        std::string value = line.substr(sep + 1);
        try {
            if (key == "reward") {
                rewardPerWin = std::stoi(value);
            } else if (key == "admin_username") {
                adminUsername = value;
            } else if (key.rfind("price_", 0) == 0) {
                std::string itemKey = key.substr(6);
                if (prices.count(itemKey)) {
                    prices[itemKey] = std::stoi(value);
                }
            }
        } catch (...) {
            // ignore a corrupted line
        }
    }

    std::ifstream wf("data/wallets.txt");
    while (std::getline(wf, line)) {
        size_t first = line.find('|');
        size_t last = line.rfind('|');
        if (first == std::string::npos || last == first) {
            continue;
        }
        try {
            int64_t id = std::stoll(line.substr(0, first));
            Wallet w;
            w.name = line.substr(first + 1, last - first - 1);
            w.money = std::stoi(line.substr(last + 1));
            wallets[id] = w;
        } catch (...) {
        }
    }

    std::ifstream gf("data/groups.txt");
    while (std::getline(gf, line)) {
        try {
            groups.push_back(std::stoll(line));
        } catch (...) {
        }
    }

    std::ifstream sf("data/settings.txt");
    while (std::getline(sf, line)) {
        size_t a = line.find('|');
        size_t b = (a == std::string::npos) ? a : line.find('|', a + 1);
        if (b == std::string::npos) {
            continue;
        }
        try {
            std::string key = line.substr(a + 1, b - a - 1);
            const SettingDef* d = findSetting(key);
            if (d) {
                settings[std::stoll(line.substr(0, a))][key] =
                    std::min(d->max, std::max(d->min, std::stoi(line.substr(b + 1))));
            }
        } catch (...) {
        }
    }

    std::ifstream inv("data/inventory.txt");
    while (std::getline(inv, line)) {
        std::istringstream fields(line);
        std::string id, key, count;
        if (std::getline(fields, id, '|') && std::getline(fields, key, '|') && std::getline(fields, count)) {
            try {
                inventory[std::stoll(id)][key] = std::stoi(count);
            } catch (...) {
            }
        }
    }

    std::ifstream df("data/diamonds.txt");
    while (std::getline(df, line)) {
        std::istringstream f(line);
        long long id = 0; int n = 0; char sep = 0;
        if (f >> id >> sep >> n) {
            gems[id] = n;
        }
    }
    std::ifstream pf("data/payments.txt");
    while (std::getline(pf, line)) {
        std::istringstream f(line);
        std::string charge, id, amount, state;
        if (std::getline(f, charge, '|') && std::getline(f, id, '|') && std::getline(f, amount, '|') && std::getline(f, state)) {
            try {
                payments[charge] = {std::stoll(id), std::stoi(amount), state == "1"};
            } catch (...) {
            }
        }
    }

    std::ifstream rf("data/roles.txt");
    while (std::getline(rf, line)) {
        size_t a = line.find('|');
        size_t b2 = (a == std::string::npos) ? a : line.find('|', a + 1);
        size_t c2 = (b2 == std::string::npos) ? b2 : line.find('|', b2 + 1);
        if (c2 == std::string::npos) {
            continue;
        }
        try {
            RoleSetting r;
            r.autoMode = (std::stoi(line.substr(a + 1, b2 - a - 1)) != 0);
            r.spies = std::stoi(line.substr(b2 + 1, c2 - b2 - 1));
            r.whites = std::stoi(line.substr(c2 + 1));
            roleSettings[std::stoll(line.substr(0, a))] = r;
        } catch (...) {
        }
    }
}

void BotStore::saveWallets() const {
    ensureDataDir();
    std::ofstream out("data/wallets.txt");
    for (const auto& entry : wallets) {
        out << entry.first << "|" << cleanName(entry.second.name) << "|" << entry.second.money << "\n";
    }
}

void BotStore::saveConfig() const {
    ensureDataDir();
    std::ofstream out("data/config.txt");
    out << "reward|" << rewardPerWin << "\n";
    out << "admin_username|" << adminUsername << "\n";
    out << "admin_id|" << adminId << "\n";
    for (const auto& p : prices) {
        out << "price_" << p.first << "|" << p.second << "\n";
    }
}

void BotStore::saveGroups() const {
    ensureDataDir();
    std::ofstream out("data/groups.txt");
    for (int64_t id : groups) {
        out << id << "\n";
    }
}

void BotStore::saveRoles() const {
    ensureDataDir();
    std::ofstream out("data/roles.txt");
    for (const auto& e : roleSettings) {
        out << e.first << "|" << (e.second.autoMode ? 1 : 0) << "|" << e.second.spies << "|" << e.second.whites << "\n";
    }
}

RoleSetting BotStore::roles(int64_t chatId) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = roleSettings.find(chatId);
    return it == roleSettings.end() ? RoleSetting() : it->second;
}

void BotStore::setRoles(int64_t chatId, const RoleSetting& setting) {
    std::lock_guard<std::mutex> lock(mtx);
    roleSettings[chatId] = setting;
    saveRoles();
}

bool BotStore::hasItem(const std::string& key) const {
    std::lock_guard<std::mutex> lock(mtx);
    return prices.count(key) > 0;
}

int BotStore::price(const std::string& key) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = prices.find(key);
    return it == prices.end() ? -1 : it->second;
}

bool BotStore::setPrice(const std::string& key, int amount) {
    std::lock_guard<std::mutex> lock(mtx);
    if (!prices.count(key) || amount < 0) {
        return false;
    }
    prices[key] = amount;
    saveConfig();
    return true;
}

int BotStore::reward() const {
    std::lock_guard<std::mutex> lock(mtx);
    return rewardPerWin;
}

void BotStore::setReward(int amount) {
    std::lock_guard<std::mutex> lock(mtx);
    rewardPerWin = std::max(0, amount);
    saveConfig();
}

int BotStore::balance(int64_t userId) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = wallets.find(userId);
    return it == wallets.end() ? 0 : it->second.money;
}

void BotStore::addMoney(int64_t userId, const std::string& name, int amount) {
    std::lock_guard<std::mutex> lock(mtx);
    Wallet& w = wallets[userId];
    if (!name.empty()) {
        w.name = cleanName(name);
    }
    w.money = std::max(0, w.money + amount);
    saveWallets();
}

bool BotStore::spend(int64_t userId, int amount) {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = wallets.find(userId);
    int have = (it == wallets.end()) ? 0 : it->second.money;
    if (amount < 0 || have < amount) {
        return false;
    }
    if (amount > 0) {
        it->second.money -= amount;
        saveWallets();
    }
    return true;
}

void BotStore::saveInventory() const {
    ensureDataDir();
    std::ofstream out("data/inventory.txt");
    for (const auto& user : inventory) {
        for (const auto& item : user.second) {
            if (item.second > 0) {
                out << user.first << "|" << item.first << "|" << item.second << "\n";
            }
        }
    }
}

bool BotStore::buyItem(int64_t userId, const std::string& key, int cost) {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = wallets.find(userId);
    int have = (it == wallets.end()) ? 0 : it->second.money;
    if (cost < 0 || have < cost) {
        return false;
    }
    if (cost > 0) {
        it->second.money -= cost;
        saveWallets();
    }
    ++inventory[userId][key];
    saveInventory();
    return true;
}

bool BotStore::takeItem(int64_t userId, const std::string& key) {
    std::lock_guard<std::mutex> lock(mtx);
    int& count = inventory[userId][key];
    if (count <= 0) {
        return false;
    }
    --count;
    saveInventory();
    return true;
}

void BotStore::giveItem(int64_t userId, const std::string& key) {
    std::lock_guard<std::mutex> lock(mtx);
    ++inventory[userId][key];
    saveInventory();
}

int BotStore::itemCount(int64_t userId, const std::string& key) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto user = inventory.find(userId);
    if (user == inventory.end()) {
        return 0;
    }
    auto item = user->second.find(key);
    return item == user->second.end() ? 0 : item->second;
}

bool BotStore::isAdmin(int64_t userId, const std::string&) {
    return userId == OWNER_ID;   // usernames can change hands, numeric IDs can't
}

int64_t BotStore::adminChatId() const {
    std::lock_guard<std::mutex> lock(mtx);
    return adminId;
}

void BotStore::rememberGroup(int64_t chatId) {
    std::lock_guard<std::mutex> lock(mtx);
    if (std::find(groups.begin(), groups.end(), chatId) == groups.end()) {
        groups.push_back(chatId);
        saveGroups();
    }
}

std::vector<int64_t> BotStore::groupIds() const {
    std::lock_guard<std::mutex> lock(mtx);
    return groups;
}

std::string BotStore::statsText() const {
    std::lock_guard<std::mutex> lock(mtx);
    long long total = 0;
    for (const auto& w : wallets) {
        total += w.second.money;
    }
    std::ostringstream oss;
    oss << "📊 Bot stats\n"
        << "👥 Players with a wallet: " << wallets.size() << "\n"
        << "💰 Money in circulation: " << total << "$\n"
        << "🏘️ Groups: " << groups.size() << "\n"
        << "🏆 Win reward: " << rewardPerWin << "$\n"
        << "🛒 Prices:";
    for (const auto& item : items()) {
        oss << "\n  " << item.key << " = " << prices.at(item.key) << "$";
    }
    return oss.str();
}

// write to a temporary file first, so a crash never leaves a half-written money file
static void writeSafely(const std::string& path, const std::string& body) {
    ensureDataDir();
    {
        std::ofstream out(path + ".tmp");
        out << body;
    }
    std::error_code ec;
    std::filesystem::rename(path + ".tmp", path, ec);
}

void BotStore::saveGems() const {
    std::ostringstream d, p;
    for (const auto& g : gems) {
        d << g.first << "|" << g.second << "\n";
    }
    for (const auto& x : payments) {
        p << x.first << "|" << x.second.userId << "|" << x.second.amount << "|" << (x.second.refunded ? 1 : 0) << "\n";
    }
    writeSafely("data/diamonds.txt", d.str());
    writeSafely("data/payments.txt", p.str());
}

int BotStore::diamonds(int64_t userId) const {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = gems.find(userId);
    return it == gems.end() ? 0 : it->second;
}

bool BotStore::spendDiamonds(int64_t userId, int amount) {
    std::lock_guard<std::mutex> lock(mtx);
    if (amount <= 0 || gems[userId] < amount) {
        return false;
    }
    gems[userId] -= amount;
    saveGems();
    return true;
}

bool BotStore::creditPayment(int64_t userId, int amount, const std::string& chargeId) {
    std::lock_guard<std::mutex> lock(mtx);
    if (payments.count(chargeId)) {
        return false;
    }
    payments[chargeId] = {userId, amount, false};
    gems[userId] += amount;
    saveGems();
    return true;
}

bool BotStore::refundPayment(const std::string& chargeId, int64_t& userId) {
    std::lock_guard<std::mutex> lock(mtx);
    auto it = payments.find(chargeId);
    if (it == payments.end() || it->second.refunded) {
        return false;
    }
    it->second.refunded = true;
    userId = it->second.userId;
    gems[userId] = std::max(0, gems[userId] - it->second.amount);
    saveGems();
    return true;
}

void BotStore::addDiamonds(int64_t userId, int amount) {
    std::lock_guard<std::mutex> lock(mtx);
    gems[userId] = std::max(0, gems[userId] + amount);
    saveGems();
}
