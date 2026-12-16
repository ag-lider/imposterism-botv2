#ifndef BOT_STORE_H
#define BOT_STORE_H

#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <cstdint>

struct ShopItem {
    std::string key;     // used in buttons and /setprice
    std::string label;
    int defaultPrice;
};

struct SettingDef {
    const char* key;
    int def;     // -1 = "use the bot owner's default"
    int min;
    int max;
    int step;
};
const SettingDef* findSetting(const std::string& key);
bool isMoneyKey(const std::string& key);   // rewards and prices: bot owner only, same in every group

// per-group role setup, changed by the group admin with buttons
struct RoleSetting {
    bool autoMode = true;
    int spies = 1;
    int whites = 1;
};

// Everything the bot remembers between runs besides the leaderboard:
//   data/wallets.txt  id|name|money
//   data/config.txt   reward, prices, admin
//   data/groups.txt   group chats the bot has been used in (for /announce)
//   data/roles.txt    chatId|auto(0/1)|spies|whites
class BotStore {
public:
    BotStore();

    // shop
    static const std::vector<ShopItem>& items();
    bool hasItem(const std::string& key) const;
    int price(const std::string& key) const;
    bool setPrice(const std::string& key, int amount);

    // money
    int reward() const;
    void setReward(int amount);
    int balance(int64_t userId) const;
    void addMoney(int64_t userId, const std::string& name, int amount);   // never goes below 0
    bool spend(int64_t userId, int amount);

    // inventory: items are bought any time and used later during a match (data/inventory.txt)
    bool buyItem(int64_t userId, const std::string& key, int cost);   // false = not enough money
    bool takeItem(int64_t userId, const std::string& key);            // false = none owned
    void giveItem(int64_t userId, const std::string& key);
    int itemCount(int64_t userId, const std::string& key) const;

    // admin: matched by @username the first time, then locked to that numeric Telegram ID
    bool isAdmin(int64_t userId, const std::string& username);
    int64_t adminChatId() const;   // 0 until the admin has used the bot once

    // groups
    void rememberGroup(int64_t chatId);
    std::vector<int64_t> groupIds() const;

    // role setup per group
    RoleSetting roles(int64_t chatId) const;
    void setRoles(int64_t chatId, const RoleSetting& setting);

    // per-chat settings (a private chat id = that user's own settings), saved in data/settings.txt
    int setting(int64_t chatId, const std::string& key) const;       // stored value or default
    void setSetting(int64_t chatId, const std::string& key, int value);   // clamped to the allowed range
    void resetSettings(int64_t chatId);                              // keeps the language
    int groupPrice(int64_t chatId, const std::string& item) const;
    int winReward(int64_t chatId) const;

    std::string statsText() const;

    // diamonds: bought only with Telegram Stars (data/diamonds.txt, data/payments.txt)
    int diamonds(int64_t userId) const;
    bool spendDiamonds(int64_t userId, int amount);
    void addDiamonds(int64_t userId, int amount);   // negative removes, never below 0
    bool creditPayment(int64_t userId, int amount, const std::string& chargeId);   // false = already counted
    bool refundPayment(const std::string& chargeId, int64_t& userId);
    bool owns(int64_t userId, const std::string& key) const { return itemCount(userId, key) > 0; }

private:
    struct Wallet {
        std::string name;
        int money = 0;
    };

    mutable std::mutex mtx;
    std::map<int64_t, Wallet> wallets;
    std::map<std::string, int> prices;
    int rewardPerWin;
    std::string adminUsername;
    int64_t adminId;
    std::vector<int64_t> groups;
    std::map<int64_t, RoleSetting> roleSettings;

    std::map<int64_t, std::map<std::string, int>> settings;
    std::map<int64_t, std::map<std::string, int>> inventory;
    void saveInventory() const;
    struct Payment { int64_t userId; int amount; bool refunded; };
    std::map<int64_t, int> gems;
    std::map<std::string, Payment> payments;
    void saveGems() const;

    void saveSettings() const;
    void load();
    void saveWallets() const;
    void saveConfig() const;
    void saveGroups() const;
    void saveRoles() const;
};

#endif
