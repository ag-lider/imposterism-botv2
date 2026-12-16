// Imposterism bot - Telegram layer (tgbot-cpp, Bot API 7.x+ signatures).
// All game rules live in GameEngine; this file only moves messages around.
#include <tgbot/tgbot.h>
#include <curl/curl.h>
#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <thread>
#include <mutex>
#include <chrono>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <random>
#include <set>
#include "GameEngine.h"
#include "BotStore.h"
#include "Messages.h"
#include "Extras.h"

static const char* BOT_VERSION = "v11 (new arcade design)";

// ------------------------------------------------------------------ settings
static const int MAX_TIMER_SECONDS  = 600;
static const char* GROUP_LINK = "https://t.me/imposterism";   // our community game group
static const char* OWNER_LINK = "https://t.me/ag_lider";
static const std::vector<std::string> CATEGORIES = {"random", "general", "food", "tech", "uzbek",
                                                    "animals", "sports", "school", "places"};

// ------------------------------------------------------------------ session
struct ChatSession {
    GameEngine engine;
    bool lobbyOpen = false;
    int remaining = 0;               // seconds left for the current timed stage
    int64_t lobbyMsgId = 0;
    int64_t timerMsgId = 0;
    int64_t decisionMsgId = 0;
    int64_t voteMsgId = 0;
    bool voteDirty = false;          // a vote came in: the ticker refreshes the vote message
    int idleRounds = 0;              // rounds in a row where nobody gave a clue (game is abandoned at 2)
    std::string payoutNote;                              // "winners earned..." text, sent once after a win
    std::set<std::pair<int64_t, std::string>> bought;    // (player, item) already bought this match
};

enum class Slot { NONE, LOBBY, TIMER, DECISION, VOTE };

// One queued Telegram call. Built while the mutex is held, sent after it is released
// so a slow network call never blocks the game state.
struct Out {
    bool edit = false;
    bool voteRefresh = false;        // rebuild this vote message from the live state right before sending
    int64_t chatId = 0;
    int64_t msgId = 0;               // for edits
    std::string text;
    TgBot::InlineKeyboardMarkup::Ptr kb;
    Slot slot = Slot::NONE;          // where to remember the message id of a sent message
    bool isDm = false;               // secret role messages
    std::string dmName;              // name to report if the DM fails
    TgBot::ReplyKeyboardMarkup::Ptr replyKb;   // the always-visible bottom button (admin only)
    std::string dice;                // e.g. "🎲": send an animated dice instead of text
    std::string sticker;             // key into data/stickers.txt
    int64_t groupId = 0;             // group to complain in if the DM fails
    std::string refundItem;          // shop DM: return this item quietly if it fails
};

static std::map<int64_t, ChatSession> sessions;
static std::mutex sessionMutex;
static std::string botUsername;
static BotStore store;   // wallets, prices, admin, known groups (saved in data/)


// ------------------------------------------------ languages
static std::string L(int lang, const std::string& key, const std::map<std::string, std::string>& vars = {}) {
    return Msg::fmt(lang, key, vars);
}
// the language of a group, or the saved language of a private chat (English until chosen)
static int chatLang(int64_t chatId) {
    return std::max(0, store.setting(chatId, "lang"));
}
// a person: their saved choice, else the language of their Telegram app
static int userLang(const TgBot::User::Ptr& user) {
    int saved = store.setting(user->id, "lang");
    return saved >= 0 ? saved : Msg::languageFromCode(user->languageCode.value_or(""));
}
static int set(int64_t chatId, const std::string& key) {
    return store.setting(chatId, key);
}

// ------------------------------------------------ fun stuff: stickers, dice, quips
// Optional stickers: data/stickers.txt with lines like  win_citizens|<file_id>
// Send any sticker to the bot in private chat and it replies with that sticker's file_id.
static std::map<std::string, std::string> stickerIds;
static std::mutex stickerMutex;

static std::string getStickerId(const std::string& key) {
    std::lock_guard<std::mutex> lock(stickerMutex);
    auto it = stickerIds.find(key);
    return it == stickerIds.end() ? std::string() : it->second;
}

static void saveStickerId(const std::string& key, const std::string& fileId) {
    std::lock_guard<std::mutex> lock(stickerMutex);
    stickerIds[key] = fileId;
    std::error_code ec;
    std::filesystem::create_directories("data", ec);
    std::ofstream out("data/stickers.txt");
    for (const auto& e : stickerIds) {
        out << e.first << "|" << e.second << "\n";
    }
}

static void loadStickers() {
    std::lock_guard<std::mutex> lock(stickerMutex);
    std::ifstream f("data/stickers.txt");
    std::string line;
    while (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        size_t sep = line.find('|');
        if (sep != std::string::npos && sep > 0 && sep + 1 < line.size()) {
            stickerIds[line.substr(0, sep)] = line.substr(sep + 1);
        }
    }
}

static void addDice(std::vector<Out>& outs, int64_t chatId, const std::string& emoji) {
    if (!set(chatId, "fun")) {
        return;
    }
    Out o;
    o.chatId = chatId;
    o.dice = emoji;
    outs.push_back(o);
}

static void addSticker(std::vector<Out>& outs, int64_t chatId, const std::string& key) {
    if (getStickerId(key).empty() || !set(chatId, "fun")) {
        return;   // no sticker configured for this event: just skip
    }
    Out o;
    o.chatId = chatId;
    o.sticker = key;
    outs.push_back(o);
}

static const std::string& pick(const std::vector<std::string>& options) {
    static std::mt19937 rng{std::random_device{}()};
    return options[rng() % options.size()];
}

static std::string pickQuip(int lang) {
    std::vector<std::string> quips = Msg::splitBar(Msg::get(lang, "turn_quips"));
    if (quips.empty()) {
        return "your move!";
    }
    return pick(quips);
}

// sticker key for the match that just ended (based on the engine's result, not on message text)
static std::string winnerStickerKey(const GameEngine& engine) {
    switch (engine.getWinner()) {
        case Winner::CITIZENS:  return "win_citizens";
        case Winner::IMPOSTORS: return "win_impostors";
        case Winner::MR_WHITE:  return "win_mrwhite";
        default:                return "";
    }
}

// -------------------------------------------------------- API wrappers
// If a tgbot-cpp update changes a signature, this is the only place to touch.
static TgBot::Message::Ptr apiSend(TgBot::Bot& bot, int64_t chatId, const std::string& text,
                                   TgBot::InlineKeyboardMarkup::Ptr kb = nullptr) {
    return bot.getApi().sendMessage(chatId, text, nullptr, nullptr, kb);
}

static void apiEdit(TgBot::Bot& bot, int64_t chatId, int64_t msgId, const std::string& text,
                    TgBot::InlineKeyboardMarkup::Ptr kb = nullptr) {
    bot.getApi().editMessageText(text, chatId, static_cast<int32_t>(msgId), "", "", nullptr, kb);
}

// ------------------------------------------------------------- helpers
static std::string formatTime(int totalSeconds) {
    if (totalSeconds < 0) {
        totalSeconds = 0;
    }
    int mins = totalSeconds / 60;
    int secs = totalSeconds % 60;
    return std::string(mins < 10 ? "0" : "") + std::to_string(mins) + ":" +
           std::string(secs < 10 ? "0" : "") + std::to_string(secs);
}

// accepts "30", "30s", " 30 S " ... returns -1 when invalid
static int parseExtraSeconds(const std::string& rawArg) {
    std::string cleaned;
    for (char c : rawArg) {
        if (std::isdigit(static_cast<unsigned char>(c))) {
            cleaned += c;
        } else if (!std::isspace(static_cast<unsigned char>(c)) && c != 's' && c != 'S') {
            return -1;
        }
    }
    if (cleaned.empty() || cleaned.size() > 4) {
        return -1;
    }
    int val = std::stoi(cleaned);
    if (val <= 0 || val > MAX_TIMER_SECONDS) {
        return -1;
    }
    return val;
}

static TgBot::InlineKeyboardButton::Ptr makeButton(const std::string& text, const std::string& data) {
    TgBot::InlineKeyboardButton::Ptr b(new TgBot::InlineKeyboardButton);
    b->text = text;
    b->callbackData = data;
    return b;
}

static TgBot::InlineKeyboardButton::Ptr makeUrlButton(const std::string& text, const std::string& url) {
    TgBot::InlineKeyboardButton::Ptr b(new TgBot::InlineKeyboardButton);
    b->text = text;
    b->url = url;
    return b;
}

static TgBot::InlineKeyboardMarkup::Ptr newKb() {
    return TgBot::InlineKeyboardMarkup::Ptr(new TgBot::InlineKeyboardMarkup);
}

static TgBot::InlineKeyboardMarkup::Ptr communityKeyboard(int l) {
    auto kb = newKb();
    kb->inlineKeyboard.push_back({makeUrlButton(L(l, "btn_community"), GROUP_LINK)});
    return kb;
}

static TgBot::InlineKeyboardMarkup::Ptr lobbyKeyboard(int64_t chatId, int l) {
    auto kb = newKb();
    kb->inlineKeyboard.push_back({makeButton(L(l, "btn_join"), "join_game"), makeButton(L(l, "btn_start"), "start_match")});
    kb->inlineKeyboard.push_back({makeButton("⏰ +" + std::to_string(set(chatId, "extra")) + "s", "extra_30"),
                                  makeButton(L(l, "btn_leave"), "lobby_leave")});
    kb->inlineKeyboard.push_back({makeButton(L(l, "btn_settings"), "menu_settings"), makeButton(L(l, "btn_cancel"), "lobby_cancel")});
    kb->inlineKeyboard.push_back({makeUrlButton(L(l, "btn_openbot"), "https://t.me/" + botUsername)});
    return kb;
}

static TgBot::InlineKeyboardMarkup::Ptr decisionKeyboard(int l) {
    auto kb = newKb();
    kb->inlineKeyboard.push_back({makeButton(L(l, "btn_votenow"), "dec_vote"), makeButton(L(l, "btn_nextround"), "dec_next")});
    return kb;
}

static TgBot::InlineKeyboardMarkup::Ptr discussionKeyboard(int64_t chatId, int l) {
    auto kb = newKb();
    kb->inlineKeyboard.push_back({makeButton("⏰ +" + std::to_string(set(chatId, "extra")) + "s", "extra_30"),
                                  makeButton(L(l, "btn_skip"), "disc_skip")});
    return kb;
}

static TgBot::InlineKeyboardMarkup::Ptr voteKeyboard(const GameEngine& engine) {
    auto kb = newKb();
    for (const auto& opt : engine.getVoteOptions()) {
        std::string label = opt.name + (opt.votes >= 0 ? " (" + std::to_string(opt.votes) + ")" : "");
        kb->inlineKeyboard.push_back({makeButton(label, "vote_" + std::to_string(opt.number))});
    }
    // last button: "not sure, skip" -> nobody leaves, everybody gives more clues
    int skips = engine.getSkipVotes();
    kb->inlineKeyboard.push_back({makeButton(L(engine.getLanguage(), "btn_voteskip") +
                                             (skips >= 0 ? " (" + std::to_string(skips) + ")" : ""), "vote_0")});
    return kb;
}

static std::string lobbyText(const ChatSession& s) {
    int l = s.engine.getLanguage();
    return L(l, "lobby_title") + "\n\n" + s.engine.getLobbyStatus() + "\n" + s.engine.getRolesSummary() +
           "\n\n" + L(l, "lobby_footer", {{"time", formatTime(s.remaining)}});
}

static std::string timeLine(const ChatSession& s) {
    return L(s.engine.getLanguage(), "time_left", {{"time", formatTime(s.remaining)}});
}

static std::string decisionText(const ChatSession& s) {
    return L(s.engine.getLanguage(), "decision_title", {{"status", s.engine.getDecisionStatusText()}}) + "\n" + timeLine(s);
}

static std::string voteText(const ChatSession& s) {
    return s.engine.getVoteStatusText() + timeLine(s);
}

static std::string discussionText(const ChatSession& s) {
    return L(s.engine.getLanguage(), "discussion", {{"time", formatTime(s.remaining)}});
}

// ---------------------------------------------------- menus (buttons for everybody)
struct Panel {
    std::string text;
    TgBot::InlineKeyboardMarkup::Ptr kb;
};

static const std::string PANEL_BUTTON = "🛠️ Admin Panel";

static Panel groupMenuPanel(int l) {
    Panel p;
    p.text = L(l, "menu_title");
    p.kb = newKb();
    p.kb->inlineKeyboard.push_back({makeUrlButton(X::t(l, "play"), "https://t.me/" + botUsername + "?start=play"),
                                    makeUrlButton(X::t(l, "diamonds"), "https://t.me/" + botUsername + "?start=diamonds")});
    p.kb->inlineKeyboard.push_back({makeButton(L(l, "btn_newgame"), "ng_menu"), makeButton(L(l, "btn_shop"), "menu_shop")});
    p.kb->inlineKeyboard.push_back({makeButton(L(l, "btn_money"), "menu_balance"), makeButton(L(l, "btn_board"), "menu_lb")});
    p.kb->inlineKeyboard.push_back({makeButton(L(l, "btn_settings"), "menu_settings"), makeButton(L(l, "btn_help"), "menu_help")});
    p.kb->inlineKeyboard.push_back({makeButton(L(l, "btn_support"), "menu_support")});
    p.kb->inlineKeyboard.push_back({makeUrlButton(L(l, "btn_community"), GROUP_LINK)});
    return p;
}

static TgBot::InlineKeyboardMarkup::Ptr playAgainKeyboard(int l) {
    auto kb = newKb();
    kb->inlineKeyboard.push_back({makeButton(L(l, "btn_playagain"), "ng_menu"), makeButton(L(l, "btn_board"), "menu_lb")});
    kb->inlineKeyboard.push_back({makeButton(L(l, "btn_shop"), "menu_shop"), makeButton(L(l, "btn_support"), "menu_support")});
    kb->inlineKeyboard.push_back({makeUrlButton(X::t(l, "play"), "https://t.me/" + botUsername + "?start=play")});
    kb->inlineKeyboard.push_back({makeUrlButton(L(l, "btn_community"), GROUP_LINK)});
    return kb;
}

static Panel supportPanel(int l, bool isPrivate) {
    Panel p;
    p.text = L(l, "support");
    p.kb = newKb();
    p.kb->inlineKeyboard.push_back({makeUrlButton(L(l, "btn_contact"), OWNER_LINK)});
    // complaints are typed in the private chat, so nobody in the group sees them
    p.kb->inlineKeyboard.push_back({isPrivate ? makeButton(L(l, "btn_report"), "sup_report")
                                              : makeUrlButton(L(l, "btn_report"), "https://t.me/" + botUsername + "?start=support")});
    p.kb->inlineKeyboard.push_back({makeUrlButton(L(l, "btn_community"), GROUP_LINK)});
    return p;
}

static Panel languagePanel(int l) {
    Panel p;
    p.text = L(l, "choose_language");
    p.kb = newKb();
    for (int i = 0; i < Msg::languageCount(); ++i) {
        p.kb->inlineKeyboard.push_back({makeButton((i == l ? "✅ " : "") + Msg::languageName(i), "lang_" + std::to_string(i))});
    }
    return p;
}

static std::string itemLabel(int l, const std::string& key) {
    return L(l, "item_" + key);
}

// gid = the group whose prices apply (0 = the bot defaults); personal = private chat, show the balance
static Panel shopPanel(int l, int64_t userId, bool personal, int64_t gid) {
    Panel p;
    std::ostringstream oss;
    p.kb = newKb();
    if (gid != 0 && !set(gid, "shop")) {
        p.text = L(l, "shop_off");
        return p;
    }
    oss << L(l, "shop_title") << "\n\n";
    for (const auto& item : BotStore::items()) {
        std::string line = itemLabel(l, item.key) + " - " + std::to_string(store.groupPrice(gid, item.key)) + "$";
        int owned = personal ? store.itemCount(userId, item.key) : 0;
        oss << line << (owned > 0 ? "  🎒 x" + std::to_string(owned) : std::string()) << "\n";
        p.kb->inlineKeyboard.push_back({makeButton(line, "buy_" + item.key)});
        if (!personal || owned > 0) {   // in a group everyone sees the same buttons
            p.kb->inlineKeyboard.push_back({makeButton(L(l, "shop_use") + ": " + itemLabel(l, item.key),
                                                       "use_" + item.key)});
        }
    }
    if (personal) {
        oss << "\n💰 " << store.balance(userId) << "$";
    }
    oss << "\n" << L(l, "shop_reward", {{"reward", std::to_string(store.winReward(gid))},
                                        {"long", std::to_string(set(gid, "longreward"))},
                                        {"after", std::to_string(set(gid, "longafter"))}});
    auto& rows = p.kb->inlineKeyboard;
    if (personal) {
        oss << "\n💎 " << store.diamonds(userId);
    }
    oss << "\n\n" << X::t(l, "gemshop");
    for (const auto& item : BotStore::items()) {
        rows.push_back({makeButton("💎" + std::to_string(X::gemPrice(item.key)) + " " + itemLabel(l, item.key), "dbuy_" + item.key)});
    }
    rows.push_back({makeButton("🛡 " + X::t(l, "shield") + " 💎" + std::to_string(X::gemPrice("shield")), "shield")});
    rows.push_back({makeButton("💱 1💎 → 50$", "d2m")});
    rows.push_back({makeUrlButton(X::t(l, "diamonds"), "https://t.me/" + botUsername + "?start=diamonds")});
    p.text = oss.str();
    return p;
}

static Panel diamondPanel(int l, int64_t userId) {
    Panel p;
    p.text = X::t(l, "gemintro") + "\n\n💎 " + std::to_string(store.diamonds(userId));
    p.kb = newKb();
    for (size_t i = 0; i < X::packs().size(); ++i) {
        const auto k = X::packs()[i];
        p.kb->inlineKeyboard.push_back({makeButton("💎 " + std::to_string(k.diamonds) + " — ⭐ " + std::to_string(k.stars),
                                                   "pack_" + std::to_string(i))});
    }
    return p;
}

static Panel playPanel(int l, const std::string& join = "") {
    Panel p;
    p.text = X::t(l, "playintro");
    p.kb = newKb();
    if (X::webUrl().empty()) {
        p.text = X::t(l, "nogames");
        return p;
    }
    TgBot::InlineKeyboardButton::Ptr b(new TgBot::InlineKeyboardButton);
    b->text = X::t(l, "play");
    b->webApp = std::make_shared<TgBot::WebAppInfo>();
    b->webApp->url = X::webUrl() + (join.empty() ? "" : "?join=" + join);
    p.kb->inlineKeyboard.push_back({b});
    return p;
}

static std::string leaderboardText(int l) {
    GameEngine tmp;
    tmp.setRules(l, 10, 3, 25, true);
    return tmp.getLeaderboardText();
}

// who may press admin buttons / use admin commands in a group: the bot owner or a Telegram group admin.
// Makes a network call: never call it while sessionMutex is held.
static std::string g_botToken;   // set once in main(), used to ask Telegram who is a group admin

static size_t curlCollect(char* data, size_t size, size_t count, void* out) {
    static_cast<std::string*>(out)->append(data, size * count);
    return size * count;
}

static bool isChatAdmin(TgBot::Bot& bot, int64_t chatId, int64_t userId, const std::string& username) {
    (void)bot;
    if (store.isAdmin(userId, username)) {
        return true;
    }
    if (chatId > 0 || g_botToken.empty()) {
        return false;
    }
    // ask Telegram directly: getChatMember answers {"ok":true,"result":{..."status":"administrator"...}}
    CURL* c = curl_easy_init();
    if (!c) {
        return false;
    }
    std::string url = "https://api.telegram.org/bot" + g_botToken + "/getChatMember?chat_id=" +
                      std::to_string(chatId) + "&user_id=" + std::to_string(userId);
    std::string body;
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, curlCollect);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 8L);
    CURLcode rc = curl_easy_perform(c);
    curl_easy_cleanup(c);
    if (rc != CURLE_OK) {
        return false;
    }
    return body.find("\"status\":\"creator\"") != std::string::npos ||
           body.find("\"status\":\"administrator\"") != std::string::npos;
}

// ---- role settings panel (group admins change spies / Mr. Whites with buttons)
static int minPlayersFor(const RoleSetting& r) {
    return r.autoMode ? 3 : std::max(3, 2 * (r.spies + r.whites));
}

static std::string settingsData(int64_t gid, const std::string& page, const std::string& op) {
    return "gs|" + std::to_string(gid) + "|" + page + "|" + op;
}

// every group setting, sent to the admin's private chat so the group never sees the category
static Panel settingsPanel(int64_t gid, const std::string& page) {
    Panel p;
    p.kb = newKb();
    auto& rows = p.kb->inlineKeyboard;
    auto button = [&](const std::string& text, const std::string& pg, const std::string& op) {
        return makeButton(text, settingsData(gid, pg, op));
    };
    // one setting = a title button with the value, then ➖ ➕
    auto number = [&](const std::string& label, const std::string& key, const std::string& value) {
        rows.push_back({button(label + ": " + value, page, "noop")});
        rows.push_back({button("➖", page, key + ":-"), button("➕", page, key + ":+")});
    };
    auto toggle = [&](const std::string& label, const std::string& key) {
        rows.push_back({button(std::string(set(gid, key) ? "✅ " : "❌ ") + label, page, key + ":t")});
    };
    auto secs = [&](const std::string& label, const std::string& key) {
        number(label, key, std::to_string(set(gid, key)) + "s");
    };
    std::string title;
    if (page == "lang") {
        title = "🌐 Game language";
        for (int i = 0; i < Msg::languageCount(); ++i) {
            rows.push_back({button((i == chatLang(gid) ? "✅ " : "") + Msg::languageName(i), page, "lang=" + std::to_string(i))});
        }
    } else if (page == "cat") {
        title = "📂 Word category (players never see it)";
        for (size_t i = 0; i < CATEGORIES.size(); ++i) {
            std::string mark = static_cast<int>(i) == set(gid, "category") ? "✅ " : "";
            rows.push_back({button(mark + CATEGORIES[i], page, "category=" + std::to_string(i))});
        }
    } else if (page == "roles") {
        RoleSetting r = store.roles(gid);
        title = std::string("🎭 Roles\n") + (r.autoMode ? "Mode: AUTO (1 spy, 2 from 7 players, Mr. White from 4)"
                : "Mode: MANUAL, needs " + std::to_string(minPlayersFor(r)) + "+ players");
        rows.push_back({button("🕵️ Spies ➖", page, "set_spy_dec"), button("Spies: " + std::to_string(r.spies), page, "noop"),
                        button("➕", page, "set_spy_inc")});
        rows.push_back({button("👻 Mr. White ➖", page, "set_wh_dec"), button("Whites: " + std::to_string(r.whites), page, "noop"),
                        button("➕", page, "set_wh_inc")});
        rows.push_back({button(std::string(r.autoMode ? "✅ " : "") + "🤖 Auto mode", page, "set_auto")});
        number("Chance a spy gets a word", "hint", std::to_string(set(gid, "hint")) + "%");
    } else if (page == "time") {
        title = "⏱️ Timers (used from the next stage)";
        secs("Lobby", "lobby");
        secs("Hint turn", "clue");
        secs("Discussion", "discuss");
        secs("Vote-now poll", "decide");
        secs("Voting", "vote");
        secs("Mr. White's guess", "guess");
        secs("Extra time button", "extra");
    } else if (page == "rules") {
        title = "📏 Game rules";
        number("Max players", "maxplayers", std::to_string(set(gid, "maxplayers")));
        number("Max words per hint", "words", std::to_string(set(gid, "words")));
        number("Hint rounds before voting", "voterounds", std::to_string(set(gid, "voterounds")));
        toggle("Story (lore) messages", "lore");
        toggle("Show who voted for whom", "openvote");
        toggle("Any player can press Start", "anystart");
        toggle("Dice and stickers", "fun");
    } else if (page == "mod") {
        title = "🛡 Moderation\nMake the bot a group admin with Delete messages and Ban users.";
        toggle("Delete links", "antilink");
        toggle("Delete join/leave messages", "cleanjoin");
        toggle("Delete bad words and mute", "badwords");
        number("Mute minutes", "mutemin", std::to_string(set(gid, "mutemin")));
    } else if (page == "money") {
        title = "💰 Money and shop";
        number("Win reward", "reward", std::to_string(store.winReward(gid)) + "$");
        number("Long game reward", "longreward", std::to_string(set(gid, "longreward")) + "$");
        number("Long game = more rounds than", "longafter", std::to_string(set(gid, "longafter")));
        toggle("Shop enabled", "shop");
        toggle("Announce purchases (no names)", "buynote");
        for (const auto& item : BotStore::items()) {
            number(item.label, "price_" + item.key, std::to_string(store.groupPrice(gid, item.key)) + "$");
        }
    } else {
        title = "⚙️ GROUP SETTINGS\nGroup ID: " + std::to_string(gid) + "\nWhat do you want to change?";
        rows.push_back({button("🌐 Language", "lang", "open"), button("📂 Category", "cat", "open")});
        rows.push_back({button("🎭 Roles", "roles", "open"), button("⏱️ Timers", "time", "open")});
        rows.push_back({button("📏 Rules", "rules", "open"), button("💰 Money & shop", "money", "open")});
        rows.push_back({button("🛡 Moderation", "mod", "open")});
        rows.push_back({button("↩️ Reset all to default", "home", "reset"), button("✅ Done", "home", "done")});
    }
    if (page != "home") {
        rows.push_back({button("⬅️ Back", "home", "open")});
    }
    p.text = title;
    return p;
}

// returns false (err filled) when the change is not allowed
static bool applyRoleChange(RoleSetting& r, const std::string& what, std::string& err) {
    if (what == "set_auto") {
        r.autoMode = true;
        return true;
    }
    if (what == "set_spy_inc" || what == "set_wh_inc") {
        bool spy = (what == "set_spy_inc");
        int& v = spy ? r.spies : r.whites;
        if (v >= 4 || r.spies + r.whites >= 5) {
            err = "Max 4 of each, and 5 impostors in total (games have at most 10 players).";
            return false;
        }
        ++v;
    } else if (what == "set_spy_dec" || what == "set_wh_dec") {
        bool spy = (what == "set_spy_dec");
        int& v = spy ? r.spies : r.whites;
        if (v <= 0 || r.spies + r.whites <= 1) {
            err = "There must be at least 1 impostor (spy or Mr. White).";
            return false;
        }
        --v;
    } else {
        err = "Unknown button.";
        return false;
    }
    r.autoMode = false;
    return true;
}

static void applySettings(ChatSession& s, int64_t chatId) {
    RoleSetting r = store.roles(chatId);
    s.engine.setRoles(r.autoMode, r.spies, r.whites);
    s.engine.setRules(chatLang(chatId), set(chatId, "maxplayers"), set(chatId, "words"),
                      set(chatId, "hint"), set(chatId, "openvote") != 0);
    s.engine.setGuessSeconds(set(chatId, "guess"));
    s.engine.setVoteAfter(set(chatId, "voterounds"));
}

static bool loadGroupWords(ChatSession& s, int64_t chatId) {
    return s.engine.loadCategory(CATEGORIES[static_cast<size_t>(set(chatId, "category"))]);
}

static void flushPayout(ChatSession& s, int64_t chatId, std::vector<Out>& outs) {
    if (s.payoutNote.empty()) {
        return;
    }
    Out o;
    o.chatId = chatId;
    o.text = s.payoutNote;
    outs.push_back(o);
    s.payoutNote.clear();
}

// ------------------------------------------- stage transitions (mutex held)
static void promptCurrentSpeaker(ChatSession& s, int64_t chatId, std::vector<Out>& outs) {
    int l = s.engine.getLanguage();
    s.remaining = set(chatId, "clue");
    Out o;
    o.chatId = chatId;
    o.text = L(l, "turn_prompt", {{"round", std::to_string(s.engine.getRound())},
                                  {"name", s.engine.getCurrentSpeakerName()},
                                  {"quip", pickQuip(l)},
                                  {"words", std::to_string(s.engine.getMaxWords())},
                                  {"seconds", std::to_string(s.remaining)}});
    outs.push_back(o);
}

static void addLore(std::vector<Out>& outs, int64_t chatId, int lang, const std::string& kind) {
    if (!set(chatId, "lore")) {
        return;
    }
    Out o;
    o.chatId = chatId;
    o.text = X::lore(lang, kind);
    outs.push_back(o);
}

static void enterClues(ChatSession& s, int64_t chatId, std::vector<Out>& outs) {
    Out o;
    o.chatId = chatId;
    o.text = L(s.engine.getLanguage(), "round_start", {{"round", std::to_string(s.engine.getRound())},
                                                       {"order", s.engine.getSpeakingOrderText()}});
    outs.push_back(o);
    promptCurrentSpeaker(s, chatId, outs);
}

static void enterDiscussion(ChatSession& s, int64_t chatId, std::vector<Out>& outs) {
    int l = s.engine.getLanguage();
    // everybody was too slow in this round? two empty rounds in a row = nobody is playing, stop the game
    if (s.engine.getCluesThisRound() == 0) {
        if (++s.idleRounds >= 2) {
            s.engine.resetGame();
            s.lobbyOpen = false;
            Out o;
            o.chatId = chatId;
            o.text = L(l, "idle_cancel");
            o.kb = playAgainKeyboard(l);
            outs.push_back(o);
            return;
        }
    } else {
        s.idleRounds = 0;
    }
    if (!s.engine.finishClueRound()) {
        enterClues(s, chatId, outs);
        return;
    }
    s.engine.startDiscussion();
    s.remaining = set(chatId, "discuss");
    Out recap;
    recap.chatId = chatId;
    recap.text = s.engine.getClueRecapText();
    outs.push_back(recap);

    Out t;
    t.chatId = chatId;
    t.text = discussionText(s);
    t.kb = discussionKeyboard(chatId, l);
    t.slot = Slot::TIMER;
    outs.push_back(t);
}

static void enterDecision(ChatSession& s, int64_t chatId, std::vector<Out>& outs) {
    s.engine.startDecision();
    s.remaining = set(chatId, "decide");
    Out o;
    o.chatId = chatId;
    o.text = decisionText(s);
    o.kb = decisionKeyboard(s.engine.getLanguage());
    o.slot = Slot::DECISION;
    outs.push_back(o);
}

static void enterVoting(ChatSession& s, int64_t chatId, std::vector<Out>& outs) {
    s.voteDirty = false;
    s.remaining = set(chatId, "vote");
    Out o;
    o.chatId = chatId;
    o.text = voteText(s);
    o.kb = voteKeyboard(s.engine);
    o.slot = Slot::VOTE;
    outs.push_back(o);
}

static void closeDecisionMessage(ChatSession& s, int64_t chatId, const std::string& text, std::vector<Out>& outs) {
    if (s.decisionMsgId != 0) {
        Out e;
        e.edit = true;
        e.chatId = chatId;
        e.msgId = s.decisionMsgId;
        e.text = text;
        outs.push_back(e);
        s.decisionMsgId = 0;
    }
}

static void closeVoteMessage(ChatSession& s, int64_t chatId, const std::string& text, std::vector<Out>& outs) {
    if (s.voteMsgId != 0) {
        Out e;
        e.edit = true;
        e.chatId = chatId;
        e.msgId = s.voteMsgId;
        e.text = text;
        outs.push_back(e);
        s.voteMsgId = 0;
    }
}

static void afterDecision(ChatSession& s, int64_t chatId, const DecisionResult& r, std::vector<Out>& outs) {
    closeDecisionMessage(s, chatId, r.message, outs);
    if (r.goToVote) {
        enterVoting(s, chatId, outs);
    } else {
        enterClues(s, chatId, outs);
    }
}

// the match is over: sticker, payout note, and "what next?" buttons
static void announceEnd(ChatSession& s, int64_t chatId, std::vector<Out>& outs) {
    addSticker(outs, chatId, winnerStickerKey(s.engine));
    flushPayout(s, chatId, outs);
    Out lb;
    lb.chatId = chatId;
    lb.text = L(s.engine.getLanguage(), "gameover");
    lb.kb = playAgainKeyboard(s.engine.getLanguage());
    outs.push_back(lb);
}

// result of a vote (everybody voted, or the voting timer ran out)
static void afterVote(ChatSession& s, int64_t chatId, const VoteResult& r, std::vector<Out>& outs) {
    if (r.tie) {
        closeVoteMessage(s, chatId, L(s.engine.getLanguage(), "vote_closed"), outs);
        Out o;
        o.chatId = chatId;
        o.text = r.feedbackMessage;
        outs.push_back(o);
        enterVoting(s, chatId, outs);
    } else if (r.skipped) {
        // skip won: nobody leaves, straight on to the next clue round
        closeVoteMessage(s, chatId, L(s.engine.getLanguage(), "vote_closed"), outs);
        Out o;
        o.chatId = chatId;
        o.text = r.feedbackMessage;
        outs.push_back(o);
        enterClues(s, chatId, outs);
    } else if (r.roundEnded) {
        closeVoteMessage(s, chatId, L(s.engine.getLanguage(), "vote_closed"), outs);
        addDice(outs, chatId, "🎯");
        Out o;
        o.chatId = chatId;
        o.text = r.feedbackMessage;
        outs.push_back(o);
        addLore(outs, chatId, s.engine.getLanguage(), r.matchOver ? "end" : "out");
        if (r.matchOver) {
            announceEnd(s, chatId, outs);
        } else if (r.awaitingMrWhiteGuess) {
            s.remaining = set(chatId, "guess");
        } else {
            enterClues(s, chatId, outs);
        }
    }
}

// admin kicks a player (also used to remove someone from the lobby). Mutex must be held.
static bool doKick(ChatSession& s, int64_t chatId, int64_t targetId, std::vector<Out>& outs, std::string& err) {
    Phase before = s.engine.getPhase();
    KickResult k = s.engine.kickPlayer(targetId);
    if (!k.ok) {
        err = k.message;
        return false;
    }
    Out note;
    note.chatId = chatId;
    note.text = L(s.engine.getLanguage(), "kicked", {{"name", k.name}});
    outs.push_back(note);
    if (k.wasLobby) {
        return true;
    }
    if (k.matchOver) {
        closeDecisionMessage(s, chatId, L(s.engine.getLanguage(), "vote_closed"), outs);
        closeVoteMessage(s, chatId, L(s.engine.getLanguage(), "vote_closed"), outs);
        Out w;
        w.chatId = chatId;
        w.text = k.message;
        outs.push_back(w);
        announceEnd(s, chatId, outs);
        return true;
    }
    if (before == Phase::CLUES && k.wasCurrentSpeaker) {
        if (s.engine.getCurrentSpeakerId() == 0) {
            enterDiscussion(s, chatId, outs);
        } else {
            promptCurrentSpeaker(s, chatId, outs);
        }
    } else if (before == Phase::DECISION) {
        DecisionResult dr = s.engine.recheckDecision();
        if (dr.resolved) {
            afterDecision(s, chatId, dr, outs);
        }
    } else if (before == Phase::VOTING) {
        VoteResult vr = s.engine.recheckVotes();
        if (vr.accepted) {
            afterVote(s, chatId, vr, outs);
        } else {
            s.voteDirty = true;
        }
    }
    return true;
}

// returns false (with err filled) when the match can't start
static bool tryStartMatch(ChatSession& s, int64_t chatId, std::vector<Out>& outs, std::string& err) {
    if (!s.lobbyOpen) {
        err = L(chatLang(chatId), "not_now");
        return false;
    }
    if (!s.engine.startMatch()) {
        err = s.engine.startError();
        return false;
    }
    s.lobbyOpen = false;
    s.idleRounds = 0;
    s.bought.clear();

    for (const auto& p : s.engine.getPlayerAssignments()) {
        Out dm;
        dm.isDm = true;
        dm.chatId = p.userId;
        dm.text = p.secretPrompt;
        dm.dmName = p.name;
        dm.groupId = chatId;
        outs.push_back(dm);
    }
    Out o;
    o.chatId = chatId;
    o.text = L(s.engine.getLanguage(), "match_started");
    outs.push_back(o);
    addDice(outs, chatId, "🎲");
    addSticker(outs, chatId, "start");
    addLore(outs, chatId, s.engine.getLanguage(), "start");
    enterClues(s, chatId, outs);
    return true;
}

// ------------------------------------------------------------ flushing
static std::mutex flushMutex;   // one sender at a time, so an old edit can never land after a newer one

static void flush(TgBot::Bot& bot, std::vector<Out>& outs) {
    std::lock_guard<std::mutex> flushLock(flushMutex);
    for (auto& o : outs) {
        try {
            if (o.voteRefresh) {
                // drop it if the vote already closed; otherwise show the CURRENT counts
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(o.chatId);
                if (it == sessions.end() || it->second.voteMsgId != o.msgId ||
                    it->second.engine.getPhase() != Phase::VOTING) {
                    continue;
                }
                o.text = voteText(it->second);
                o.kb = voteKeyboard(it->second.engine);
            }
            if (o.replyKb) {
                bot.getApi().sendMessage(o.chatId, o.text, nullptr, nullptr, o.replyKb);
                continue;
            }
            if (!o.dice.empty()) {
                try {
                    // (chatId, disableNotification, replyParameters, replyMarkup, emoji)
                    bot.getApi().sendDice(o.chatId, false, nullptr, TgBot::InlineKeyboardMarkup::Ptr(), o.dice);
                } catch (const std::exception& e) {
                    std::cerr << "sendDice failed: " << e.what() << "\n";
                    apiSend(bot, o.chatId, o.dice + o.dice + o.dice);
                }
                continue;
            }
            if (!o.sticker.empty()) {
                bot.getApi().sendSticker(o.chatId, getStickerId(o.sticker));
                continue;
            }
            if (o.edit) {
                apiEdit(bot, o.chatId, o.msgId, o.text, o.kb);
            } else if (o.isDm) {
                try {
                    apiSend(bot, o.chatId, o.text);
                } catch (...) {
                    if (!o.refundItem.empty()) {
                        // a shop answer: never tell the group who used it, just return the item
                        store.giveItem(o.chatId, o.refundItem);
                        std::lock_guard<std::mutex> lock(sessionMutex);
                        auto it = sessions.find(o.groupId);
                        if (it != sessions.end()) {
                            it->second.bought.erase(std::make_pair(o.chatId, o.refundItem));
                        }
                    } else {
                        apiSend(bot, o.groupId, L(chatLang(o.groupId), "dm_fail", {{"name", o.dmName}, {"bot", botUsername}}));
                    }
                }
            } else {
                auto sent = apiSend(bot, o.chatId, o.text, o.kb);
                if (o.slot != Slot::NONE && sent) {
                    std::lock_guard<std::mutex> lock(sessionMutex);
                    auto it = sessions.find(o.chatId);
                    if (it != sessions.end()) {
                        int64_t id = sent->messageId;
                        if (o.slot == Slot::LOBBY)    it->second.lobbyMsgId = id;
                        if (o.slot == Slot::TIMER)    it->second.timerMsgId = id;
                        if (o.slot == Slot::DECISION) it->second.decisionMsgId = id;
                        if (o.slot == Slot::VOTE)     it->second.voteMsgId = id;
                    }
                }
            }
        } catch (const std::exception& e) {
            // most common: "message is not modified" or a message that was deleted
            std::cerr << "API note: " << e.what() << "\n";
        }
    }
    outs.clear();
}

// ------------------------------------------------------------- ticker
// One thread, one tick per second, for every chat. Replaces a thread per timer.
static void tickerLoop(TgBot::Bot& bot) {
    int tick = 0;
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        ++tick;
        bool refreshMessages = (tick % 5 == 0);   // edit timer messages every 5s (rate limits)
        std::vector<Out> outs;

        {
            std::lock_guard<std::mutex> lock(sessionMutex);
            for (auto& entry : sessions) {
                int64_t chatId = entry.first;
                ChatSession& s = entry.second;

                if (s.lobbyOpen) {
                    if (--s.remaining <= 0) {
                        std::string err;
                        if (s.engine.playerCount() >= 3) {
                            if (!tryStartMatch(s, chatId, outs, err)) {
                                // the chosen roles don't fit this number of players: use Auto instead
                                s.engine.setRoles(true, 1, 1);
                                Out note;
                                note.chatId = chatId;
                                note.text = "⚠️ " + err + " " + L(s.engine.getLanguage(), "roles_auto");
                                outs.push_back(note);
                                if (!tryStartMatch(s, chatId, outs, err)) {
                                    s.lobbyOpen = false;
                                    s.engine.resetGame();
                                }
                            }
                        } else {
                            s.lobbyOpen = false;
                            s.engine.resetGame();
                            Out o;
                            o.chatId = chatId;
                            o.text = L(s.engine.getLanguage(), "lobby_closed");
                            outs.push_back(o);
                        }
                    } else if (refreshMessages && s.lobbyMsgId != 0) {
                        Out e;
                        e.edit = true;
                        e.chatId = chatId;
                        e.msgId = s.lobbyMsgId;
                        e.text = lobbyText(s);
                        e.kb = lobbyKeyboard(chatId, s.engine.getLanguage());
                        outs.push_back(e);
                    }
                    continue;
                }

                if (!s.engine.isMatchActive()) {
                    continue;
                }

                Phase ph = s.engine.getPhase();
                if (ph == Phase::CLUES) {
                    if (--s.remaining <= 0) {
                        ClueResult r = s.engine.skipCurrentSpeaker();
                        Out note;
                        note.chatId = chatId;
                        note.text = r.message;
                        outs.push_back(note);
                        if (r.roundComplete) {
                            enterDiscussion(s, chatId, outs);
                        } else {
                            promptCurrentSpeaker(s, chatId, outs);
                        }
                    }
                } else if (ph == Phase::DISCUSSION) {
                    if (--s.remaining <= 0) {
                        if (s.timerMsgId != 0) {
                            Out e;
                            e.edit = true;
                            e.chatId = chatId;
                            e.msgId = s.timerMsgId;
                            e.text = L(s.engine.getLanguage(), "discussion_end");
                            outs.push_back(e);
                        }
                        enterDecision(s, chatId, outs);
                    } else if (refreshMessages && s.timerMsgId != 0) {
                        Out e;
                        e.edit = true;
                        e.chatId = chatId;
                        e.msgId = s.timerMsgId;
                        e.text = discussionText(s);
                        e.kb = discussionKeyboard(chatId, s.engine.getLanguage());
                        outs.push_back(e);
                    }
                } else if (ph == Phase::DECISION) {
                    if (--s.remaining <= 0) {
                        DecisionResult r = s.engine.resolveDecision();
                        afterDecision(s, chatId, r, outs);
                    } else if (refreshMessages && s.decisionMsgId != 0) {
                        Out e;
                        e.edit = true;
                        e.chatId = chatId;
                        e.msgId = s.decisionMsgId;
                        e.text = decisionText(s);
                        e.kb = decisionKeyboard(s.engine.getLanguage());
                        outs.push_back(e);
                    }
                } else if (ph == Phase::VOTING) {
                    if (--s.remaining <= 0) {
                        VoteResult r = s.engine.resolveVotesTimeout();
                        afterVote(s, chatId, r, outs);
                    } else if ((refreshMessages || s.voteDirty) && s.voteMsgId != 0) {
                        s.voteDirty = false;
                        Out e;
                        e.edit = true;
                        e.voteRefresh = true;
                        e.chatId = chatId;
                        e.msgId = s.voteMsgId;
                        outs.push_back(e);
                    }
                } else if (ph == Phase::MR_WHITE_GUESS) {
                    if (--s.remaining <= 0) {
                        Out o;
                        o.chatId = chatId;
                        o.text = s.engine.timeoutMrWhiteGuess();
                        outs.push_back(o);
                        if (s.engine.isMatchActive()) {
                            enterClues(s, chatId, outs);
                        } else {
                            announceEnd(s, chatId, outs);
                        }
                    }
                }
            }
        }
        flush(bot, outs);
    }
}

// ------------------------------------------------------------ admin panel (private chat)
// A permanent "🛠️ Admin Panel" button sits under the admin's keyboard. Menus are inline buttons;
// when a value is needed the bot asks for it and the admin's NEXT message is taken as the answer.
struct AdminPending {
    std::string kind;   // text | price | reward | announce | announce_ready | sticker
    std::string key;
    std::string text;
};
static std::map<int64_t, AdminPending> adminPending;   // guarded by sessionMutex

static const std::vector<std::pair<std::string, std::string>> STICKER_SLOTS = {
    {"start", "🎬 Match start"}, {"win_citizens", "🏆 Citizens win"},
    {"win_impostors", "😈 Impostors win"}, {"win_mrwhite", "👻 Mr. White wins"}};

static Panel panelWithButton(const std::string& text, const std::string& label, const std::string& data) {
    Panel p;
    p.text = text;
    p.kb = newKb();
    p.kb->inlineKeyboard.push_back({makeButton(label, data)});
    return p;
}

static Panel panelHome() {
    Panel p;
    p.text = "🛠️ ADMIN PANEL\n\nWhat do you want to change?";
    p.kb = newKb();
    p.kb->inlineKeyboard.push_back({makeButton("✏️ Edit texts", "adm_texts"), makeButton("💰 Prices", "adm_prices")});
    p.kb->inlineKeyboard.push_back({makeButton("🏆 Win reward", "adm_reward"), makeButton("📢 Announce", "adm_announce")});
    p.kb->inlineKeyboard.push_back({makeButton("🎨 Stickers", "adm_stickers"), makeButton("📊 Stats", "adm_stats")});
    p.kb->inlineKeyboard.push_back({makeButton("💎 Diamond prices", "adm_gems"), makeButton("🤬 Bad words", "adm_words")});
    p.kb->inlineKeyboard.push_back({makeButton("👛 Give / take money & diamonds", "adm_bal")});
    return p;
}

static Panel panelGems() {
    Panel p;
    p.text = "💎 DIAMOND PRICES\n\nTap a pack to change its price:";
    p.kb = newKb();
    for (const auto& k : X::packs()) {
        std::string d = std::to_string(k.diamonds);
        p.kb->inlineKeyboard.push_back({makeButton(d + " 💎 = " + std::to_string(k.stars) + " ⭐", "adm_gp_" + d),
                                        makeButton("🗑", "adm_gx_" + d)});
    }
    p.kb->inlineKeyboard.push_back({makeButton("⭐ Price of one diamond (all packs)", "adm_gall")});
    p.kb->inlineKeyboard.push_back({makeButton("➕ New pack", "adm_gnew"), makeButton("⬅️ Back", "adm_home")});
    return p;
}

static Panel panelWords() {
    Panel p;
    std::string added = X::addedBadWords();
    p.text = "🤬 BAD WORDS\n\nPeople who send them in groups are muted.\nAdded by you: " +
             (added.empty() ? std::string("none yet") : added.substr(0, 3000));
    p.kb = newKb();
    p.kb->inlineKeyboard.push_back({makeButton("➕ Block words", "adm_wadd"), makeButton("➖ Allow words", "adm_wdel")});
    p.kb->inlineKeyboard.push_back({makeButton("⬅️ Back", "adm_home")});
    return p;
}

static Panel panelBalances() {
    Panel p;
    p.text = "👛 BALANCES\n\nWhat do you want to do?";
    p.kb = newKb();
    p.kb->inlineKeyboard.push_back({makeButton("➕ 💎", "adm_b_gems+"), makeButton("➖ 💎", "adm_b_gems-")});
    p.kb->inlineKeyboard.push_back({makeButton("➕ 💰", "adm_b_cash+"), makeButton("➖ 💰", "adm_b_cash-")});
    p.kb->inlineKeyboard.push_back({makeButton("⬅️ Back", "adm_home")});
    return p;
}

static Panel panelTexts() {
    Panel p;
    p.text = "✏️ EDIT TEXTS\n\nWhich part of the game do you want to change?";
    p.kb = newKb();
    std::vector<std::string> names = Msg::categoryNames();
    for (size_t i = 0; i < names.size(); i += 2) {
        std::vector<TgBot::InlineKeyboardButton::Ptr> row;
        row.push_back(makeButton(names[i], "adm_cat_" + std::to_string(i)));
        if (i + 1 < names.size()) {
            row.push_back(makeButton(names[i + 1], "adm_cat_" + std::to_string(i + 1)));
        }
        p.kb->inlineKeyboard.push_back(row);
    }
    p.kb->inlineKeyboard.push_back({makeButton("⬅️ Back", "adm_home")});
    return p;
}

static Panel panelCategory(int l, int category) {
    Panel p;
    std::vector<std::string> names = Msg::categoryNames();
    p.text = (category >= 0 && category < static_cast<int>(names.size()) ? names[category] : std::string("Texts")) +
             "\nLanguage: " + Msg::languageName(l) + " (change it with the 🌐 button)\n\nTap the message you want to change (✅ = already changed):";
    p.kb = newKb();
    for (const auto& key : Msg::keysInCategory(category)) {
        p.kb->inlineKeyboard.push_back({makeButton(Msg::label(key) + (Msg::isCustom(l, key) ? " ✅" : ""), "adm_edit_" + key)});
    }
    p.kb->inlineKeyboard.push_back({makeButton("⬅️ Back", "adm_texts")});
    return p;
}

static Panel panelEdit(int l, const std::string& key) {
    Panel p;
    std::string vars = Msg::placeholders(key);
    p.text = "✏️ " + Msg::label(key) + (Msg::isCustom(l, key) ? "  ✅ (changed)" : "") + " [" + Msg::languageName(l) + "]" +
             "\n\n📄 Current message:\n" + Msg::get(l, key) + "\n\n" +
             (vars.empty() ? std::string() : "🔧 Keep these placeholders, they become real values: " + vars + "\n\n") +
             "✍️ What should the NEW message be? Send it to me now (it can be several lines).";
    p.kb = newKb();
    p.kb->inlineKeyboard.push_back({makeButton("↩️ Reset to default", "adm_reset_" + key), makeButton("❌ Cancel", "adm_cancel")});
    return p;
}

static Panel panelPrices() {
    Panel p;
    p.text = "💰 SHOP PRICES\n\nTap an item to change its price:";
    p.kb = newKb();
    for (const auto& item : BotStore::items()) {
        p.kb->inlineKeyboard.push_back({makeButton(item.label + " - " + std::to_string(store.price(item.key)) + "$", "adm_price_" + item.key)});
    }
    p.kb->inlineKeyboard.push_back({makeButton("⬅️ Back", "adm_home")});
    return p;
}

static Panel panelStickers() {
    Panel p;
    p.text = "🎨 STICKERS\n\nPick the moment, then send me the sticker you want there (✅ = set):";
    p.kb = newKb();
    for (const auto& slot : STICKER_SLOTS) {
        p.kb->inlineKeyboard.push_back({makeButton(slot.second + (getStickerId(slot.first).empty() ? "" : " ✅"), "adm_stk_" + slot.first)});
    }
    p.kb->inlineKeyboard.push_back({makeButton("⬅️ Back", "adm_home")});
    return p;
}

static TgBot::ReplyKeyboardMarkup::Ptr mainReplyKeyboard(int l, bool admin) {
    TgBot::ReplyKeyboardMarkup::Ptr kb(new TgBot::ReplyKeyboardMarkup);
    auto btn = [](const std::string& text) {
        TgBot::KeyboardButton::Ptr b(new TgBot::KeyboardButton);
        b->text = text;
        return b;
    };
    kb->keyboard.push_back({btn(X::t(l, "play")), btn(X::t(l, "diamonds"))});
    kb->keyboard.push_back({btn(L(l, "btn_money")), btn(L(l, "btn_board"))});
    kb->keyboard.push_back({btn(L(l, "btn_shop")), btn(L(l, "btn_help"))});
    kb->keyboard.push_back({btn(L(l, "btn_support")), btn(L(l, "btn_language"))});
    if (admin) {
        kb->keyboard.push_back({btn(PANEL_BUTTON)});
    }
    kb->resizeKeyboard = true;
    kb->isPersistent = true;
    return kb;
}

static void addMainKeyboard(std::vector<Out>& outs, int64_t chatId, int l, bool admin) {
    Out o;
    o.chatId = chatId;
    o.text = L(l, "keyboard_ready");
    o.replyKb = mainReplyKeyboard(l, admin);
    outs.push_back(o);
}

static void addAdminKeyboard(std::vector<Out>& outs, int64_t chatId) {
    addMainKeyboard(outs, chatId, chatLang(chatId), true);
}

static void showPanel(std::vector<Out>& outs, int64_t chatId, int64_t msgId, const Panel& p) {
    Out e;
    e.edit = true;
    e.chatId = chatId;
    e.msgId = msgId;
    e.text = p.text;
    e.kb = p.kb;
    outs.push_back(e);
}

static void sendPanel(std::vector<Out>& outs, int64_t chatId, const Panel& p) {
    Out o;
    o.chatId = chatId;
    o.text = p.text;
    o.kb = p.kb;
    outs.push_back(o);
}

// an inline button was pressed in the admin's private chat
static void adminCallback(const std::string& data, int64_t userId, int64_t chatId, int64_t msgId,
                          std::vector<Out>& outs, std::string& toast, bool& alert) {
    std::lock_guard<std::mutex> lock(sessionMutex);

    if (data == "adm_home" || data == "adm_cancel") {
        adminPending.erase(userId);
        showPanel(outs, chatId, msgId, panelHome());
    } else if (data == "adm_texts") {
        adminPending.erase(userId);
        showPanel(outs, chatId, msgId, panelTexts());
    } else if (data.rfind("adm_cat_", 0) == 0) {
        showPanel(outs, chatId, msgId, panelCategory(chatLang(userId), std::atoi(data.c_str() + 8)));
    } else if (data.rfind("adm_edit_", 0) == 0) {
        std::string key = data.substr(9);
        if (!Msg::exists(key)) {
            toast = "Unknown text.";
            alert = true;
            return;
        }
        adminPending[userId] = {"text", key, ""};
        showPanel(outs, chatId, msgId, panelEdit(chatLang(userId), key));
    } else if (data.rfind("adm_reset_", 0) == 0) {
        std::string key = data.substr(10);
        if (!Msg::reset(chatLang(userId), key)) {
            toast = "Unknown text.";
            alert = true;
            return;
        }
        adminPending[userId] = {"text", key, ""};
        toast = "↩️ Back to the default!";
        showPanel(outs, chatId, msgId, panelEdit(chatLang(userId), key));
    } else if (data == "adm_gems" || data == "adm_words" || data == "adm_bal") {
        adminPending.erase(userId);
        showPanel(outs, chatId, msgId, data == "adm_gems" ? panelGems() : data == "adm_words" ? panelWords() : panelBalances());
    } else if (data.rfind("adm_gx_", 0) == 0) {
        bool ok = X::setPack(std::atoi(data.c_str() + 7), 0);
        toast = ok ? "🗑 Removed" : "Keep at least one pack.";
        alert = !ok;
        showPanel(outs, chatId, msgId, panelGems());
    } else if (data.rfind("adm_g", 0) == 0 || data.rfind("adm_w", 0) == 0 || data.rfind("adm_b_", 0) == 0) {
        AdminPending next;
        std::string ask;
        if (data.rfind("adm_gp_", 0) == 0) {
            next = {"pack", data.substr(7), ""};
            ask = "💎 How many ⭐ should " + next.key + " diamonds cost? Send a number.";
        } else if (data == "adm_gall") {
            next = {"packall", "", ""};
            ask = "💎 How many ⭐ should ONE diamond cost? Send a number.\n(4 ⭐ is about 1000 so'm)";
        } else if (data == "adm_gnew") {
            next = {"packnew", "", ""};
            ask = "➕ Send the diamonds and the stars, for example:\n200 800";
        } else if (data == "adm_wadd") {
            next = {"wordadd", "", ""};
            ask = "🤬 Send me the words people must not send in groups (spaces between them).\nword* also blocks longer forms.";
        } else if (data == "adm_wdel") {
            next = {"worddel", "", ""};
            ask = "Send me the words to allow again.";
        } else {
            next = {"balance", data.substr(6), ""};
            ask = "Send the user ID and the amount, for example:\n123456789 50\n(A player gets the ID with /id)";
        }
        adminPending[userId] = next;
        showPanel(outs, chatId, msgId, panelWithButton(ask, "❌ Cancel", "adm_cancel"));
    } else if (data == "adm_prices") {
        adminPending.erase(userId);
        showPanel(outs, chatId, msgId, panelPrices());
    } else if (data.rfind("adm_price_", 0) == 0) {
        std::string key = data.substr(10);
        if (!store.hasItem(key)) {
            toast = "Unknown item.";
            alert = true;
            return;
        }
        adminPending[userId] = {"price", key, ""};
        showPanel(outs, chatId, msgId, panelWithButton(
            "💰 Price of '" + key + "' is now " + std::to_string(store.price(key)) + "$\n\n✍️ What should the NEW price be? Send me a number.",
            "❌ Cancel", "adm_cancel"));
    } else if (data == "adm_reward") {
        adminPending[userId] = {"reward", "", ""};
        showPanel(outs, chatId, msgId, panelWithButton(
            "🏆 Each winner currently earns " + std::to_string(store.reward()) + "$\n\n✍️ What should the NEW reward be? Send me a number.",
            "❌ Cancel", "adm_cancel"));
    } else if (data == "adm_announce") {
        adminPending[userId] = {"announce", "", ""};
        showPanel(outs, chatId, msgId, panelWithButton(
            "📢 ANNOUNCE\n\nIt goes to all " + std::to_string(store.groupIds().size()) +
            " group(s) the bot is used in.\n\n✍️ Send me the message you want to post (you'll see a preview first).",
            "❌ Cancel", "adm_cancel"));
    } else if (data == "adm_send_ann") {
        auto it = adminPending.find(userId);
        if (it == adminPending.end() || it->second.kind != "announce_ready") {
            toast = "Nothing to send.";
            alert = true;
            return;
        }
        std::vector<int64_t> groups = store.groupIds();
        for (int64_t gid : groups) {
            Out o;
            o.chatId = gid;
            o.text = "📢 " + it->second.text;
            outs.push_back(o);
        }
        adminPending.erase(it);
        toast = "📢 Sending!";
        showPanel(outs, chatId, msgId, panelWithButton("✅ Sent to " + std::to_string(groups.size()) + " group(s).", "⬅️ Admin panel", "adm_home"));
    } else if (data == "adm_stickers") {
        adminPending.erase(userId);
        showPanel(outs, chatId, msgId, panelStickers());
    } else if (data.rfind("adm_stk_", 0) == 0) {
        std::string key = data.substr(8);
        adminPending[userId] = {"sticker", key, ""};
        showPanel(outs, chatId, msgId, panelWithButton(
            "🎨 Send me the sticker you want for this moment now.\n(Just send any sticker in this chat.)",
            "❌ Cancel", "adm_cancel"));
    } else if (data == "adm_stats") {
        showPanel(outs, chatId, msgId, panelWithButton(store.statsText(), "⬅️ Admin panel", "adm_home"));
    }
}

static bool parseWholeNumber(const std::string& text, long long& value) {
    std::string t;
    for (char c : text) {
        if (!std::isspace(static_cast<unsigned char>(c)) && c != '$') {
            t += c;
        }
    }
    if (t.empty() || t.size() > 9) {
        return false;
    }
    for (char c : t) {
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    value = std::stoll(t);
    return true;
}

static std::set<int64_t> supportPending;                       // guarded by sessionMutex
static std::map<int64_t, std::chrono::steady_clock::time_point> supportLast;

static bool isButton(const std::string& text, const std::string& key) {
    for (int i = 0; i < Msg::languageCount(); ++i) {
        if (text == L(i, key)) {
            return true;
        }
    }
    return false;
}

// a person's own running match (0 = none), used for shop prices in private chat
static int64_t matchOf(int64_t userId) {
    std::lock_guard<std::mutex> lock(sessionMutex);
    for (auto& entry : sessions) {
        if (entry.second.engine.isMatchActive() && entry.second.engine.isAlivePlayer(userId)) {
            return entry.first;
        }
    }
    return 0;
}

// a normal player pressed a bottom button or is writing to the owner. Returns true when handled.
static bool handleUserDm(TgBot::Bot& bot, TgBot::Message::Ptr message) {
    if (!message->from) {
        return false;
    }
    std::string text = message->text.value_or("");
    int64_t chatId = message->chat->id;
    int64_t userId = message->from->id;
    int l = userLang(message->from);
    Panel p;
    if (X::is(text, "play")) {
        p = playPanel(l);
    } else if (X::is(text, "diamonds")) {
        p = diamondPanel(l, userId);
    } else if (isButton(text, "btn_shop")) {
        p = shopPanel(l, userId, true, matchOf(userId));
    } else if (isButton(text, "btn_money")) {
        p.text = L(l, "balance", {{"name", message->from->firstName}, {"money", std::to_string(store.balance(userId))}});
    } else if (isButton(text, "btn_board")) {
        p.text = leaderboardText(l);
    } else if (isButton(text, "btn_help")) {
        p = {L(l, "help"), communityKeyboard(l)};
    } else if (isButton(text, "btn_support")) {
        p = supportPanel(l, true);
    } else if (isButton(text, "btn_language")) {
        p = languagePanel(l);
    }
    bool waiting = false;
    bool tooSoon = false;
    {
        std::lock_guard<std::mutex> lock(sessionMutex);
        if (!p.text.empty() || text == PANEL_BUTTON) {
            supportPending.erase(userId);
        } else if (!text.empty() && supportPending.erase(userId) > 0) {
            waiting = true;
            auto last = supportLast.find(userId);
            tooSoon = last != supportLast.end() && std::chrono::steady_clock::now() - last->second < std::chrono::seconds(60);
        }
    }
    if (!p.text.empty()) {
        apiSend(bot, chatId, p.text, p.kb);
        return true;
    }
    if (!waiting) {
        return false;
    }
    if (tooSoon) {
        apiSend(bot, chatId, L(l, "support_wait"));
        return true;
    }
    std::string result = "support_fail";
    if (store.adminChatId() != 0) {
        try {
            std::string user = message->from->username.value_or("");
            apiSend(bot, store.adminChatId(), "📩 SUPPORT MESSAGE\nFrom: " + message->from->firstName +
                    (user.empty() ? "" : " (@" + user + ")") + "\nID: " + std::to_string(userId) + "\n\n" +
                    text.substr(0, 3500));
            result = "support_sent";
            std::lock_guard<std::mutex> lock(sessionMutex);
            supportLast[userId] = std::chrono::steady_clock::now();
        } catch (const std::exception& e) {
            std::cerr << "support forward failed: " << e.what() << "\n";
        }
    }
    apiSend(bot, chatId, L(l, result));
    return true;
}

// the admin typed something (or sent a sticker) in the private chat
static void handleAdminDm(TgBot::Bot& bot, TgBot::Message::Ptr message) {
    if (!message->from || !store.isAdmin(message->from->id, message->from->username.value_or(""))) {
        return;   // everyone else is ignored in private chat
    }
    int64_t userId = message->from->id;
    int64_t chatId = message->chat->id;
    std::string text = message->text.value_or("");
    std::vector<Out> outs;
    {
        std::lock_guard<std::mutex> lock(sessionMutex);
        auto it = adminPending.find(userId);
        bool waiting = (it != adminPending.end());

        if (text == PANEL_BUTTON) {
            adminPending.erase(userId);
            sendPanel(outs, chatId, panelHome());
        } else if (message->sticker) {
            if (waiting && it->second.kind == "sticker") {
                saveStickerId(it->second.key, message->sticker->fileId);
                adminPending.erase(it);
                sendPanel(outs, chatId, panelWithButton("✅ Sticker saved! It will be used from the next game.", "⬅️ Admin panel", "adm_home"));
            } else {
                sendPanel(outs, chatId, panelWithButton("🎨 To use this sticker: Admin Panel → Stickers → pick the moment → send it again.", "🎨 Stickers", "adm_stickers"));
            }
        } else if (waiting && !text.empty()) {
            AdminPending pending = it->second;
            std::istringstream in(text);
            std::string result, back;
            bool mine = true;
            if (pending.kind == "pack" || pending.kind == "packall" || pending.kind == "packnew") {
                back = "adm_gems";
                long long a = 0, b = 0;
                if (pending.kind == "packnew") {
                    if ((in >> a >> b) && b > 0 && X::setPack(static_cast<int>(a), static_cast<int>(b))) {
                        result = "✅ New pack saved.";
                    }
                } else if (parseWholeNumber(text, a) && a > 0 && a <= 10000) {
                    if (pending.kind == "pack") {
                        if (X::setPack(std::atoi(pending.key.c_str()), static_cast<int>(a))) {
                            result = "✅ Price saved.";
                        }
                    } else {
                        bool fits = true;
                        for (const auto& k : X::packs()) {
                            fits = fits && k.diamonds * a <= 10000;
                        }
                        if (fits) {
                            for (const auto& k : X::packs()) {
                                X::setPack(k.diamonds, static_cast<int>(k.diamonds * a));
                            }
                            result = "✅ One diamond now costs " + std::to_string(a) + " ⭐";
                        }
                    }
                }
            } else if (pending.kind == "wordadd" || pending.kind == "worddel") {
                back = "adm_words";
                std::string word;
                int count = 0;
                while (in >> word) {
                    count += X::editBadWord(word, pending.kind == "wordadd") ? 1 : 0;
                }
                if (count > 0) {
                    result = "✅ " + std::to_string(count) + (pending.kind == "wordadd" ? " word(s) blocked." : " word(s) allowed.");
                }
            } else if (pending.kind == "balance") {
                back = "adm_bal";
                long long target = 0, amount = 0;
                if ((in >> target >> amount) && target > 0 && amount > 0 && amount <= 1000000) {
                    int n = static_cast<int>(pending.key.back() == '-' ? -amount : amount);
                    if (pending.key.rfind("gems", 0) == 0) {
                        store.addDiamonds(target, n);
                    } else {
                        store.addMoney(target, "", n);
                    }
                    result = "✅ " + std::to_string(target) + " now has 💎 " + std::to_string(store.diamonds(target)) +
                             " and " + std::to_string(store.balance(target)) + "$";
                }
            } else {
                mine = false;
            }
            if (mine) {
                if (result.empty()) {
                    sendPanel(outs, chatId, panelWithButton("⚠️ I couldn't use that. Check the example and send it again.", "❌ Cancel", "adm_cancel"));
                } else {
                    adminPending.erase(it);
                    sendPanel(outs, chatId, panelWithButton(result, "⬅️ Back", back));
                }
            } else if (pending.kind == "text") {
                for (size_t pos = 0; (pos = text.find("\\n", pos)) != std::string::npos; ++pos) {
                    text.replace(pos, 2, "\n");   // a typed \n also works as a line break
                }
                if (text.size() > 3500) {
                    sendPanel(outs, chatId, panelWithButton("⚠️ That's too long (max 3500 characters). Send a shorter one.", "❌ Cancel", "adm_cancel"));
                } else {
                    Msg::set(chatLang(userId), pending.key, text);
                    adminPending.erase(it);
                    Panel done = panelWithButton("✅ Saved '" + Msg::label(pending.key) + "'. This is how it looks now:\n\n" + text,
                                                 "✏️ Edit more texts", "adm_texts");
                    done.kb->inlineKeyboard.push_back({makeButton("⬅️ Admin panel", "adm_home")});
                    sendPanel(outs, chatId, done);
                }
            } else if (pending.kind == "price" || pending.kind == "reward") {
                long long value = 0;
                if (!parseWholeNumber(text, value) || value > (pending.kind == "price" ? 1000000 : 100000)) {
                    sendPanel(outs, chatId, panelWithButton("⚠️ Please send just a whole number (for example 50).", "❌ Cancel", "adm_cancel"));
                } else {
                    if (pending.kind == "price") {
                        store.setPrice(pending.key, static_cast<int>(value));
                    } else {
                        store.setReward(static_cast<int>(value));
                    }
                    adminPending.erase(it);
                    sendPanel(outs, chatId, panelWithButton("✅ Done! New value: " + std::to_string(value) + "$", "⬅️ Admin panel", "adm_home"));
                }
            } else if (pending.kind == "announce") {
                it->second.kind = "announce_ready";
                it->second.text = text;
                Panel preview;
                preview.text = "📢 PREVIEW (this is what the groups will see):\n\n📢 " + text;
                preview.kb = newKb();
                preview.kb->inlineKeyboard.push_back({makeButton("✅ Send to all groups", "adm_send_ann"), makeButton("❌ Cancel", "adm_cancel")});
                sendPanel(outs, chatId, preview);
            }
        }
    }
    flush(bot, outs);
}

// ------------------------------------------------------------ admin helpers
static bool checkAdmin(TgBot::Bot& bot, TgBot::Message::Ptr message) {
    if (message->from && store.isAdmin(message->from->id, message->from->username.value_or(""))) {
        return true;
    }
    apiSend(bot, message->chat->id, "⛔ Admins only.");
    return false;
}

// everything after "/command " (keeps line breaks, so ads can be multi-line)
static std::string argsAfterCommand(const std::string& text) {
    size_t i = text.find_first_of(" \n\t");
    if (i == std::string::npos) {
        return "";
    }
    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) {
        ++i;
    }
    return text.substr(i);
}

// opens a lobby in a group (used by /newgame and by the category buttons)
static bool createLobby(int64_t chatId, std::vector<Out>& outs, std::string& err) {
    std::lock_guard<std::mutex> lock(sessionMutex);
    ChatSession& s = sessions[chatId];
    int l = chatLang(chatId);
    if (s.engine.isMatchActive()) {
        err = L(l, "err_running");
        return false;
    }
    if (s.lobbyOpen) {
        err = L(l, "lobby_already");
        return false;
    }
    s.engine.resetGame();
    applySettings(s, chatId);
    if (!loadGroupWords(s, chatId)) {
        err = L(l, "err_nowords");
        return false;
    }
    s.bought.clear();
    s.payoutNote.clear();
    s.idleRounds = 0;
    // pay the winners; the engine calls this once when a match ends (mutex already held)
    s.engine.setWinCallback([&s, chatId](const std::vector<std::pair<int64_t, std::string>>& winners) {
        // long games pay more
        int reward = s.engine.getRound() > set(chatId, "longafter") ? set(chatId, "longreward") : store.winReward(chatId);
        if (reward <= 0 || winners.empty()) {
            return;
        }
        std::string names;
        for (const auto& w : winners) {
            store.addMoney(w.first, w.second, reward);
            names += (names.empty() ? "" : ", ") + w.second;
        }
        s.payoutNote = L(s.engine.getLanguage(), "payout", {{"reward", std::to_string(reward)}, {"names", names}});
    });
    store.rememberGroup(chatId);
    s.remaining = set(chatId, "lobby");
    s.lobbyOpen = true;
    s.lobbyMsgId = 0;

    Out o;
    o.chatId = chatId;
    o.text = lobbyText(s);
    o.kb = lobbyKeyboard(chatId, s.engine.getLanguage());
    o.slot = Slot::LOBBY;
    outs.push_back(o);
    return true;
}

// group admins get the settings in their private chat
static bool sendSettings(TgBot::Bot& bot, int64_t gid, int64_t userId) {
    Panel p = settingsPanel(gid, "home");
    try {
        apiSend(bot, userId, p.text, p.kb);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

// a button of the settings panel: "gs|<group>|<page>|<op>"
static void settingsCallback(TgBot::Bot& bot, const std::string& data, int64_t userId, const std::string& username,
                             int64_t chatId, int64_t msgId, std::vector<Out>& outs, std::string& toast, bool& alert) {
    std::istringstream in(data);
    std::string tag, gidText, page, op;
    std::getline(in, tag, '|');
    std::getline(in, gidText, '|');
    std::getline(in, page, '|');
    std::getline(in, op);
    int64_t gid = std::atoll(gidText.c_str());
    if (gid >= 0 || !isChatAdmin(bot, gid, userId, username)) {
        toast = L(chatLang(chatId), "only_admin");
        alert = true;
        return;
    }
    if (op == "noop") {
        return;
    }
    std::string changedKey = op.substr(0, op.find_first_of(":="));
    if (isMoneyKey(changedKey) && !store.isAdmin(userId, username)) {
        toast = "⛔ Only @ag_lider can change rewards and prices.";
        alert = true;
        return;
    }
    if (op == "done") {
        showPanel(outs, chatId, msgId, {"✅ Settings saved. Open them again with /settings in the group.", nullptr});
        return;
    }
    if (op == "reset") {
        store.resetSettings(gid);
        toast = "Back to default.";
    } else if (op.rfind("set_", 0) == 0) {
        RoleSetting r = store.roles(gid);
        std::string err;
        if (!applyRoleChange(r, op, err)) {
            toast = err;
            alert = true;
            return;
        }
        store.setRoles(gid, r);
    } else if (op.find('=') != std::string::npos) {
        size_t eq = op.find('=');
        store.setSetting(gid, op.substr(0, eq), std::atoi(op.c_str() + eq + 1));
        toast = "Saved!";
    } else if (op.find(':') != std::string::npos) {
        std::string key = op.substr(0, op.find(':'));
        const SettingDef* d = findSetting(key);
        if (!d) {
            return;
        }
        int value = set(gid, key);
        if (key == "reward") {
            value = store.winReward(gid);
        } else if (key.rfind("price_", 0) == 0) {
            value = store.groupPrice(gid, key.substr(6));
        }
        char how = op.back();
        int next = how == 't' ? !value : value + (how == '+' ? d->step : -d->step);
        next = std::min(d->max, std::max(d->min, next));
        if (key == "reward") {
            store.setReward(next);
        } else if (key.rfind("price_", 0) == 0) {
            store.setPrice(key.substr(6), next);
        } else {
            store.setSetting(gid, key, next);
        }
        toast = "Saved!";
    }
    {
        std::lock_guard<std::mutex> lock(sessionMutex);
        auto it = sessions.find(gid);
        // an open lobby picks the change up at once; a running match keeps its language and words
        if (it != sessions.end() && it->second.lobbyOpen && !it->second.engine.isMatchActive()) {
            applySettings(it->second, gid);
            if (op.rfind("lang=", 0) == 0 || op.rfind("category=", 0) == 0 || op == "reset") {
                loadGroupWords(it->second, gid);
            }
        }
    }
    showPanel(outs, chatId, msgId, settingsPanel(gid, page));
}

// ------------------------------------------------------------ group moderation
// true = the message was removed, do not treat it as a clue
static bool moderate(TgBot::Bot& bot, const TgBot::Message::Ptr& message) {
    int64_t chatId = message->chat->id;
    if (chatId >= 0) {
        return false;
    }
    auto remove = [&] {
        try {
            bot.getApi().deleteMessage(chatId, message->messageId);
            return true;
        } catch (const std::exception& e) {
            std::cerr << "delete failed (is the bot a group admin?): " << e.what() << "\n";
            return false;
        }
    };
    if (X::isJoinOrLeave(message)) {
        return set(chatId, "cleanjoin") != 0 && remove();
    }
    bool link = set(chatId, "antilink") && X::hasLink(message);
    bool rude = set(chatId, "badwords") &&
                X::isBad(message->text.value_or("") + " " + message->caption.value_or(""));
    if ((!link && !rude) || !message->from || message->senderChat ||   // anonymous admins and linked channels
        isChatAdmin(bot, chatId, message->from->id, message->from->username.value_or(""))) {
        return false;
    }
    if (!remove()) {
        return false;
    }
    int l = chatLang(chatId);
    std::string note = "🚫 " + message->from->firstName + ": " + X::t(l, link ? "nolinks" : "noswear");
    if (rude) {
        int minutes = set(chatId, "mutemin");
        if (X::mute(chatId, message->from->id, minutes)) {
            note += " 🔇 " + std::to_string(minutes) + " min";
        }
    }
    try {
        apiSend(bot, chatId, note);
    } catch (const std::exception&) {
    }
    return true;
}

// ---------------------------------------------------------------- main
int main() {
    const char* envToken = std::getenv("BOT_TOKEN");
    if (envToken == nullptr || std::string(envToken).empty()) {
        std::cerr << "Error: BOT_TOKEN environment variable is not set.\n";
        return 1;
    }
    std::string token(envToken);
    g_botToken = token;
    TgBot::Bot bot(token);

    try {
        botUsername = bot.getApi().getMe()->username.value_or("");
    } catch (const std::exception& e) {
        std::cerr << "Could not reach Telegram: " << e.what() << "\n";
        return 1;
    }

    Msg::load();

    // ---- the "/" menu that appears when you type / in a chat
    try {
        std::vector<TgBot::BotCommand::Ptr> cmds;
        auto add = [&cmds](const std::string& c, const std::string& d) {
            TgBot::BotCommand::Ptr bc(new TgBot::BotCommand);
            bc->command = c;
            bc->description = d;
            cmds.push_back(bc);
        };
        add("play", "🕹 Play games");
        add("diamonds", "💎 Buy diamonds");
        add("balance", "💰 Show your money");
        add("leaderboard", "🏆 All-time leaderboard");
        add("menu", "📋 Open the button menu");
        add("lore", "📜 The story of Imposterism");
        add("terms", "📄 Purchase terms");
        add("paysupport", "💳 Payment help");
        add("newgame", "🎮 Open a lobby");
        add("settings", "⚙️ Group admins: all game settings");
        add("support", "📞 Owner contact, complaints and ideas");
        add("language", "🌐 Change language");
        add("kick", "👢 Group admins: kick a player (reply to them or use buttons)");
        add("players", "👥 Numbered list of players");
        add("extra", "⏰ Add seconds to the timer, e.g. /extra 30");
        add("shop", "🛒 Spend money on secret advantages");
        add("stop", "🛑 Cancel the current game");
        add("help", "📖 How to play");
        add("version", "🤖 Which bot version is running");
        bot.getApi().setMyCommands(cmds);
    } catch (const std::exception& e) {
        std::cerr << "setMyCommands failed: " << e.what() << "\n";
    }

    // ---- /start (private chat): this is what lets the bot DM a player
    auto startHandler = [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        if (chatId < 0) {
            store.rememberGroup(chatId);
            Panel p = groupMenuPanel(chatLang(chatId));
            apiSend(bot, chatId, p.text, p.kb);
            return;
        }
        if (!message->from) {
            return;
        }
        int l = userLang(message->from);
        bool admin = store.isAdmin(message->from->id, message->from->username.value_or(""));
        std::string arg = argsAfterCommand(message->text.value_or(""));
        if (arg.rfind("join_", 0) == 0 && arg.size() <= 12 &&
            std::all_of(arg.begin() + 5, arg.end(), [](unsigned char c) { return std::isalnum(c); })) {
            Panel p = playPanel(l, arg.substr(5));
            apiSend(bot, chatId, p.text, p.kb);
        } else if (arg == "play" || arg == "diamonds") {
            Panel p = arg == "play" ? playPanel(l) : diamondPanel(l, message->from->id);
            apiSend(bot, chatId, p.text, p.kb);
        } else if (arg == "support") {
            Panel p = supportPanel(l, true);
            apiSend(bot, chatId, p.text, p.kb);
        } else {
            apiSend(bot, chatId, L(l, "welcome"), communityKeyboard(l));
        }
        std::vector<Out> outs;
        addMainKeyboard(outs, chatId, l, admin);
        flush(bot, outs);
    };
    bot.getEvents().onCommand("start", startHandler);
    bot.getEvents().onCommand("menu", startHandler);

    for (const std::string cmd : {"play", "diamonds"}) {
        bot.getEvents().onCommand(cmd, [&bot, cmd](TgBot::Message::Ptr message) {
            int64_t chatId = message->chat->id;
            if (!message->from) {
                return;
            }
            int l = chatId > 0 ? userLang(message->from) : chatLang(chatId);
            if (chatId < 0) {   // Telegram allows mini app buttons only in private chats
                auto kb = newKb();
                kb->inlineKeyboard.push_back({makeUrlButton(X::t(l, cmd), "https://t.me/" + botUsername + "?start=" + cmd)});
                apiSend(bot, chatId, X::t(l, cmd), kb);
                return;
            }
            Panel p = cmd == "play" ? playPanel(l) : diamondPanel(l, message->from->id);
            apiSend(bot, chatId, p.text, p.kb);
        });
    }
    bot.getEvents().onCommand("lore", [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        int l = (chatId > 0 && message->from) ? userLang(message->from) : chatLang(chatId);
        apiSend(bot, chatId, X::lore(l, "story"));
    });
    // owner only: /adddiamonds 50 (as a reply) or /adddiamonds <user id> 50, same for the others
    for (const std::string cmd : {"adddiamonds", "removediamonds", "addmoney", "removemoney"}) {
        bot.getEvents().onCommand(cmd, [&bot, cmd](TgBot::Message::Ptr message) {
            if (!checkAdmin(bot, message)) {
                return;
            }
            std::istringstream in(argsAfterCommand(message->text.value_or("")));
            long long target = 0, amount = 0;
            std::string name;
            if (message->replyToMessage && message->replyToMessage->from) {
                target = message->replyToMessage->from->id;
                name = message->replyToMessage->from->firstName;
                in >> amount;
            } else {
                in >> target >> amount;
            }
            if (target <= 0 || amount <= 0 || amount > 1000000) {
                apiSend(bot, message->chat->id, "Reply to a player: /" + cmd + " 50\nOr: /" + cmd + " <user id> 50\nGet an id with /id");
                return;
            }
            int n = static_cast<int>(cmd.rfind("remove", 0) == 0 ? -amount : amount);
            bool gems = cmd.find("diamonds") != std::string::npos;
            if (gems) {
                store.addDiamonds(target, n);
            } else {
                store.addMoney(target, name, n);
            }
            apiSend(bot, message->chat->id, "✅ " + std::to_string(target) + ": " +
                    (gems ? "💎 " + std::to_string(store.diamonds(target)) : "💰 " + std::to_string(store.balance(target)) + "$"));
        });
    }
    // owner only: bad words and diamond prices
    for (const std::string cmd : {"addword", "delword"}) {
        bot.getEvents().onCommand(cmd, [&bot, cmd](TgBot::Message::Ptr message) {
            if (!checkAdmin(bot, message)) {
                return;
            }
            std::istringstream in(argsAfterCommand(message->text.value_or("")));
            std::string word, done;
            while (in >> word) {
                if (X::editBadWord(word, cmd == "addword")) {
                    done += " " + word;
                }
            }
            apiSend(bot, message->chat->id, done.empty()
                    ? "Usage: /" + cmd + " word1 word2\nword* = every word starting with it (3+ letters)"
                    : (cmd == "addword" ? "✅ Blocked:" : "✅ Allowed:") + done);
        });
    }
    bot.getEvents().onCommand("words", [&bot](TgBot::Message::Ptr message) {
        if (checkAdmin(bot, message) && message->chat->id > 0) {
            apiSend(bot, message->chat->id, "Words you added: " + X::addedBadWords().substr(0, 3500));
        }
    });
    bot.getEvents().onCommand("packs", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::string text = "💎 Packs:";
        for (const auto& p : X::packs()) {
            text += "\n" + std::to_string(p.diamonds) + " 💎 = " + std::to_string(p.stars) + " ⭐";
        }
        apiSend(bot, message->chat->id, text + "\n\n/setpack <diamonds> <stars> adds or changes\n/setpack <diamonds> 0 removes");
    });
    bot.getEvents().onCommand("setpack", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::istringstream in(argsAfterCommand(message->text.value_or("")));
        int diamonds = 0, stars = -1;
        bool ok = (in >> diamonds >> stars) && X::setPack(diamonds, stars);
        apiSend(bot, message->chat->id, ok ? "✅ Saved. See /packs" : "Usage: /setpack <diamonds> <stars 0-10000> (1 to 8 packs)");
    });
    bot.getEvents().onCommand("id", [&bot](TgBot::Message::Ptr message) {
        auto who = message->replyToMessage && message->replyToMessage->from ? message->replyToMessage->from : message->from;
        if (who) {
            apiSend(bot, message->chat->id, std::to_string(who->id));
        }
    });
    // payments
    bot.getEvents().onCommand("terms", [&bot](TgBot::Message::Ptr message) {
        apiSend(bot, message->chat->id, X::t(message->from ? userLang(message->from) : 0, "terms"));
    });
    bot.getEvents().onCommand("paysupport", [&bot](TgBot::Message::Ptr message) {
        int l = message->from ? userLang(message->from) : 0;
        apiSend(bot, message->chat->id, X::t(l, "paysupport") + " " + OWNER_LINK);
    });
    bot.getEvents().onCommand("refund", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::string charge = argsAfterCommand(message->text.value_or(""));
        int64_t userId = 0;
        bool ok = store.refundPayment(charge, userId) && X::refundStars(userId, charge);
        apiSend(bot, message->chat->id, ok ? "✅ Refunded" : "⚠️ Refund failed: /refund <charge id>");
    });
    bot.getEvents().onPreCheckoutQuery([&bot](TgBot::PreCheckoutQuery::Ptr q) {
        bool ok = X::validOrder(q->invoicePayload, q->from->id, q->totalAmount, q->currency);
        try {
            bot.getApi().answerPreCheckoutQuery(q->id, ok, ok ? "" : "Order expired, please try again.");
        } catch (const std::exception& e) {
            std::cerr << "pre-checkout failed: " << e.what() << "\n";
        }
    });
    bot.getEvents().onCommand("support", [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        int l = (chatId > 0 && message->from) ? userLang(message->from) : chatLang(chatId);
        Panel p = supportPanel(l, chatId > 0);
        apiSend(bot, chatId, p.text, p.kb);
    });

    bot.getEvents().onCommand("cancel", [](TgBot::Message::Ptr message) {
        if (message->from && message->chat->id > 0) {
            std::lock_guard<std::mutex> lock(sessionMutex);
            supportPending.erase(message->from->id);
            adminPending.erase(message->from->id);
        }
    });

    auto settingsHandler = [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        if (chatId > 0) {
            if (message->from) {
                Panel p = languagePanel(userLang(message->from));
                bool isSettings = message->text.value_or("").rfind("/settings", 0) == 0;
                apiSend(bot, chatId, isSettings ? L(userLang(message->from), "use_in_group") : p.text,
                        isSettings ? nullptr : p.kb);
            }
            return;
        }
        int l = chatLang(chatId);
        if (!message->from || !isChatAdmin(bot, chatId, message->from->id, message->from->username.value_or(""))) {
            apiSend(bot, chatId, L(l, "only_admin"));
            return;
        }
        bool sent = sendSettings(bot, chatId, message->from->id);
        apiSend(bot, chatId, sent ? L(l, "settings_sent") : L(l, "press_start", {{"bot", botUsername}}));
    };
    bot.getEvents().onCommand("settings", settingsHandler);
    bot.getEvents().onCommand("language", settingsHandler);

    bot.getEvents().onCommand("admin", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        if (message->chat->id < 0) {
            apiSend(bot, message->chat->id, "🛠️ Open me in a private chat to use the admin panel: https://t.me/" + botUsername);
            return;
        }
        std::vector<Out> outs;
        addAdminKeyboard(outs, message->chat->id);
        sendPanel(outs, message->chat->id, panelHome());
        flush(bot, outs);
    });

    bot.getEvents().onCommand("help", [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        int l = (chatId > 0 && message->from) ? userLang(message->from) : chatLang(chatId);
        apiSend(bot, chatId, L(l, "help"), communityKeyboard(l));
    });

    bot.getEvents().onCommand("version", [&bot](TgBot::Message::Ptr message) {
        apiSend(bot, message->chat->id, std::string("🤖 Bot version: ") + BOT_VERSION);
    });

    bot.getEvents().onCommand("newgame", [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        if (chatId > 0) {
            apiSend(bot, chatId, L(chatLang(chatId), "use_in_group"), communityKeyboard(chatLang(chatId)));
            return;
        }
        std::vector<Out> outs;
        std::string err;
        if (!createLobby(chatId, outs, err)) {
            apiSend(bot, chatId, err);
            return;
        }
        flush(bot, outs);
    });

    // ---- /stop: group admins only
    bot.getEvents().onCommand("stop", [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        if (!message->from || !isChatAdmin(bot, chatId, message->from->id, message->from->username.value_or(""))) {
            apiSend(bot, chatId, L(chatLang(chatId), "only_admin"));
            return;
        }
        {
            std::lock_guard<std::mutex> lock(sessionMutex);
            auto it = sessions.find(chatId);
            if (it == sessions.end() || (!it->second.lobbyOpen && !it->second.engine.isMatchActive())) {
                apiSend(bot, chatId, L(chatLang(chatId), "kick_nogame"));
                return;
            }
            it->second.lobbyOpen = false;
            it->second.engine.resetGame();
        }
        Panel p = groupMenuPanel(chatLang(chatId));
        apiSend(bot, chatId, L(chatLang(chatId), "cancelled"), p.kb);
    });

    // ---- group admin tools: kick, players
    bot.getEvents().onCommand("players", [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        std::string text;
        {
            std::lock_guard<std::mutex> lock(sessionMutex);
            auto it = sessions.find(chatId);
            text = (it == sessions.end()) ? L(chatLang(chatId), "kick_nogame") : it->second.engine.getPlayersText();
        }
        apiSend(bot, chatId, text);
    });

    // /kick (buttons), reply to a player with /kick, or /kick <number from /players>
    bot.getEvents().onCommand("kick", [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        if (chatId > 0) {
            apiSend(bot, chatId, L(chatLang(chatId), "use_in_group"));
            return;
        }
        if (!message->from || !isChatAdmin(bot, chatId, message->from->id, message->from->username.value_or(""))) {
            apiSend(bot, chatId, L(chatLang(chatId), "only_admin"));
            return;
        }
        int64_t targetId = 0;
        int number = 0;
        bool haveNumber = false;
        {
            // a typed number always wins; otherwise the replied-to player
            std::istringstream iss(message->text.value_or(""));
            std::string cmd;
            iss >> cmd;
            if (iss >> number) {
                haveNumber = true;
            } else if (message->replyToMessage && message->replyToMessage->from) {
                targetId = message->replyToMessage->from->id;
            }
        }
        std::vector<Out> outs;
        std::string reply;
        {
            std::lock_guard<std::mutex> lock(sessionMutex);
            auto it = sessions.find(chatId);
            if (it == sessions.end() || (!it->second.lobbyOpen && !it->second.engine.isMatchActive())) {
                reply = L(chatLang(chatId), "kick_nogame");
            } else {
                ChatSession& s = it->second;
                if (haveNumber) {
                    targetId = s.engine.userIdByNumber(number);
                    if (targetId == 0) {
                        reply = L(s.engine.getLanguage(), "kick_notin") + " /players";
                    }
                }
                if (reply.empty() && targetId == 0) {
                    Out o;
                    o.chatId = chatId;
                    o.text = L(s.engine.getLanguage(), "kick_who");
                    o.kb = newKb();
                    for (const auto& entry : s.engine.getKickList()) {
                        o.kb->inlineKeyboard.push_back({makeButton(std::to_string(entry.first) + ". " + entry.second,
                                "kick_" + std::to_string(s.engine.userIdByNumber(entry.first)))});
                    }
                    outs.push_back(o);
                } else if (reply.empty()) {
                    std::string err;
                    if (!doKick(s, chatId, targetId, outs, err)) {
                        reply = "⚠️ " + err;
                    }
                }
            }
        }
        if (!reply.empty()) {
            apiSend(bot, chatId, reply);
        }
        flush(bot, outs);
    });

    // ---- /extra <seconds>  (/extratime kept as an alias)
    auto extraHandler = [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        std::string text = message->text.value_or("");
        size_t spacePos = text.find(' ');
        if (spacePos == std::string::npos) {
            apiSend(bot, chatId, "Usage: /extra <seconds> (e.g., /extra 30 or /extra 30s)");
            return;
        }
        int extra = parseExtraSeconds(text.substr(spacePos + 1));
        if (extra <= 0) {
            apiSend(bot, chatId, "Invalid input. Enter a number of seconds from 1 to 600.");
            return;
        }

        std::vector<Out> outs;
        {
            std::lock_guard<std::mutex> lock(sessionMutex);
            auto it = sessions.find(chatId);
            if (it == sessions.end()) {
                apiSend(bot, chatId, L(chatLang(chatId), "no_timer"));
                return;
            }
            ChatSession& s = it->second;
            bool lobbyTimer = s.lobbyOpen;
            bool discussTimer = s.engine.isMatchActive() && s.engine.getPhase() == Phase::DISCUSSION;
            if (!lobbyTimer && !discussTimer) {
                apiSend(bot, chatId, L(chatLang(chatId), "no_timer"));
                return;
            }
            s.remaining = std::min(s.remaining + extra, 600);   // 10 minutes at most
            Out o;
            o.chatId = chatId;
            o.text = L(s.engine.getLanguage(), "added", {{"n", std::to_string(extra)}, {"time", formatTime(s.remaining)}});
            outs.push_back(o);
        }
        flush(bot, outs);
    };
    bot.getEvents().onCommand("extra", extraHandler);
    bot.getEvents().onCommand("extratime", extraHandler);

    bot.getEvents().onCommand("leaderboard", [&bot](TgBot::Message::Ptr message) {
        apiSend(bot, message->chat->id, leaderboardText(chatLang(message->chat->id)));
    });

    // ---- money and shop
    bot.getEvents().onCommand("balance", [&bot](TgBot::Message::Ptr message) {
        if (!message->from) {
            return;
        }
        if (message->chat->id < 0) {
            store.rememberGroup(message->chat->id);
        }
        int64_t chatId = message->chat->id;
        int l = chatId > 0 ? userLang(message->from) : chatLang(chatId);
        apiSend(bot, chatId, L(l, "balance", {{"name", message->from->firstName},
                                              {"money", std::to_string(store.balance(message->from->id))}}));
    });

    bot.getEvents().onCommand("shop", [&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        if (chatId < 0) {
            store.rememberGroup(chatId);
        }
        int64_t userId = message->from ? message->from->id : 0;
        int l = (chatId > 0 && message->from) ? userLang(message->from) : chatLang(chatId);
        Panel p = shopPanel(l, userId, chatId > 0, chatId > 0 ? matchOf(userId) : chatId);
        apiSend(bot, chatId, p.text, p.kb);
    });

    // ---- admin tools (only @ag_lider; locked to his numeric ID after the first use)
    bot.getEvents().onCommand("adminhelp", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        apiSend(bot, message->chat->id,
                "🛠️ ADMIN COMMANDS (tip: the 🛠️ Admin Panel button does all of this with menus)\n"
                "/announce <text> - in private chat: sends to ALL groups; inside a group: only that group\n"
                "/setprice <word|letter|detect> <amount> - change a shop price\n"
                "/setreward <normal> [long game] - money paid to each winner, e.g. /setreward 10 20\n"
                "/give <amount> (reply to a player's message) or /give <userId> <amount> - add money (negative takes it)\n"
                "/setsticker <key> - reply to a sticker to use it in games (keys: start, win_citizens, win_impostors, win_mrwhite)\n"
                "/msgs - list every editable text; /showmsg <key>, /setmsg <key> <text>, /resetmsg <key> change them\n"
                "/stats - players, money, groups, prices");
    });

    bot.getEvents().onCommand("announce", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        int64_t chatId = message->chat->id;
        std::string body = argsAfterCommand(message->text.value_or(""));
        if (body.empty()) {
            apiSend(bot, chatId, "Usage: /announce <text>\nIn private chat it goes to every group the bot is in.");
            return;
        }
        if (chatId < 0) {
            apiSend(bot, chatId, "📢 " + body);
            return;
        }
        std::vector<int64_t> ids = store.groupIds();
        size_t ok = 0;
        for (int64_t gid : ids) {
            try {
                apiSend(bot, gid, "📢 " + body);
                ++ok;
            } catch (...) {
                // bot was removed from that group
            }
        }
        apiSend(bot, chatId, "✅ Sent to " + std::to_string(ok) + "/" + std::to_string(ids.size()) + " groups.");
    });

    bot.getEvents().onCommand("setprice", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::istringstream iss(message->text.value_or(""));
        std::string cmd, key;
        long long amount = -1;
        if (!(iss >> cmd >> key >> amount) || amount < 0 || amount > 1000000 || !store.hasItem(key)) {
            apiSend(bot, message->chat->id, "Usage: /setprice <word|letter|detect> <amount 0-1000000>");
            return;
        }
        store.setPrice(key, static_cast<int>(amount));
        apiSend(bot, message->chat->id, "✅ Price of '" + key + "' is now " + std::to_string(amount) + "$");
    });

    bot.getEvents().onCommand("setreward", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::istringstream iss(message->text.value_or(""));
        std::string cmd;
        long long amount = -1;
        if (!(iss >> cmd >> amount) || amount < 0 || amount > 100000) {
            apiSend(bot, message->chat->id, "Usage: /setreward <amount 0-100000>");
            return;
        }
        store.setReward(static_cast<int>(amount));
        long long longAmount = -1;
        if (iss >> longAmount) {
            store.setSetting(0, "longreward", static_cast<int>(std::min(longAmount, 50LL)));   // 0-50
        }
        apiSend(bot, message->chat->id, "✅ Winners now earn " + std::to_string(amount) + "$, long games " +
                                        std::to_string(store.setting(0, "longreward")) + "$");
    });

    bot.getEvents().onCommand("give", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        int64_t chatId = message->chat->id;
        std::istringstream iss(message->text.value_or(""));
        std::string cmd;
        iss >> cmd;
        long long first = 0, second = 0;
        int64_t targetId = 0;
        std::string targetName;
        long long amount = 0;
        bool ok = false;
        if (message->replyToMessage && message->replyToMessage->from) {
            targetId = message->replyToMessage->from->id;
            targetName = message->replyToMessage->from->firstName;
            ok = static_cast<bool>(iss >> amount);
        } else if (iss >> first >> second) {
            targetId = first;
            amount = second;
            ok = true;
        }
        if (!ok || targetId == 0 || amount < -100000 || amount > 100000) {
            apiSend(bot, chatId, "Usage: reply to a player with /give <amount>, or /give <userId> <amount> (max 100000)");
            return;
        }
        store.addMoney(targetId, targetName, static_cast<int>(amount));
        apiSend(bot, chatId, "✅ Done. New balance: " + std::to_string(store.balance(targetId)) + "$");
    });

    bot.getEvents().onCommand("setsticker", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::istringstream iss(message->text.value_or(""));
        std::string cmd, key;
        iss >> cmd >> key;
        bool validKey = (key == "start" || key == "win_citizens" || key == "win_impostors" || key == "win_mrwhite");
        if (!validKey || !message->replyToMessage || !message->replyToMessage->sticker) {
            apiSend(bot, message->chat->id,
                    "Usage: send me a sticker, then REPLY to it with /setsticker <key>\n"
                    "Keys: start, win_citizens, win_impostors, win_mrwhite");
            return;
        }
        saveStickerId(key, message->replyToMessage->sticker->fileId);
        apiSend(bot, message->chat->id, "✅ Sticker saved for '" + key + "'. It will be used from the next game.");
    });

    // ---- message editor: change ANY text the bot says
    bot.getEvents().onCommand("msgs", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::ostringstream oss;
        oss << "✏️ EDITABLE MESSAGES (✅ = you changed it)\n\n";
        for (const auto& key : Msg::keys()) {
            oss << (Msg::isCustom(chatLang(message->from->id), key) ? "✅ " : "▫️ ") << key;
            std::string vars = Msg::placeholders(key);
            if (!vars.empty()) {
                oss << "  " << vars;
            }
            oss << "\n";
        }
        oss << "\n/showmsg <key> - see the text\n/setmsg <key> <new text> - change it (can be several lines)\n/resetmsg <key> - back to default\n"
               "Keep the {placeholders} in your text, they get replaced by real values.";
        apiSend(bot, message->chat->id, oss.str());
    });

    bot.getEvents().onCommand("showmsg", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::istringstream iss(message->text.value_or(""));
        std::string cmd, key;
        iss >> cmd >> key;
        if (!Msg::exists(key)) {
            apiSend(bot, message->chat->id, "Unknown key. Use /msgs to see all keys.");
            return;
        }
        std::string vars = Msg::placeholders(key);
        apiSend(bot, message->chat->id,
                std::string(Msg::isCustom(chatLang(message->from->id), key) ? "✅ (custom) " : "▫️ (default) ") + key +
                (vars.empty() ? "" : "   placeholders: " + vars) + "\n\n" + Msg::get(chatLang(message->from->id), key));
    });

    bot.getEvents().onCommand("setmsg", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::string rest = argsAfterCommand(message->text.value_or(""));
        size_t split = rest.find_first_of(" \n\t");
        std::string key = rest.substr(0, split);
        std::string body = (split == std::string::npos) ? "" : rest.substr(split);
        size_t first = body.find_first_not_of(" \n\t");
        body = (first == std::string::npos) ? "" : body.substr(first);
        // also accept a typed \n as a line break
        for (size_t pos = 0; (pos = body.find("\\n", pos)) != std::string::npos; ++pos) {
            body.replace(pos, 2, "\n");
        }
        if (!Msg::exists(key) || body.empty() || body.size() > 3500) {
            apiSend(bot, message->chat->id,
                    "Usage: /setmsg <key> <new text>\nSee keys with /msgs. Text can't be empty or longer than 3500 characters.");
            return;
        }
        Msg::set(chatLang(message->from->id), key, body);
        apiSend(bot, message->chat->id, "✅ Saved '" + key + "'. Preview:\n\n" + body);
    });

    bot.getEvents().onCommand("resetmsg", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        std::istringstream iss(message->text.value_or(""));
        std::string cmd, key;
        iss >> cmd >> key;
        if (!Msg::reset(chatLang(message->from->id), key)) {
            apiSend(bot, message->chat->id, "Unknown key. Use /msgs to see all keys.");
            return;
        }
        apiSend(bot, message->chat->id, "↩️ '" + key + "' is back to the default:\n\n" + Msg::get(chatLang(message->from->id), key));
    });

    bot.getEvents().onCommand("stats", [&bot](TgBot::Message::Ptr message) {
        if (!checkAdmin(bot, message)) {
            return;
        }
        apiSend(bot, message->chat->id, store.statsText());
    });

    // ---- inline buttons
    bot.getEvents().onCallbackQuery([&bot](TgBot::CallbackQuery::Ptr query) {
        auto* msgPtr = std::get_if<TgBot::Message::Ptr>(&query->message->value);
        if (msgPtr == nullptr || *msgPtr == nullptr) {
            bot.getApi().answerCallbackQuery(query->id);
            return;
        }
        int64_t chatId = (*msgPtr)->chat->id;
        int64_t userId = query->from->id;
        std::string firstName = query->from->firstName;
        std::string username = query->from->username.value_or("");
        std::string data = query->data.value_or("");

        std::vector<Out> outs;
        std::string toast;
        bool alert = false;

        // language of this chat: the group's setting, or the person's own in private
        int l = chatId > 0 ? userLang(query->from) : chatLang(chatId);

        try {
            if (data.rfind("gs|", 0) == 0) {
                settingsCallback(bot, data, userId, username, chatId, (*msgPtr)->messageId, outs, toast, alert);
            } else if (data.rfind("pack_", 0) == 0) {
                if (chatId < 0) {
                    toast = L(l, "press_start", {{"bot", botUsername}});
                    alert = true;
                } else {
                    std::string link = X::invoiceLink(userId, std::atoi(data.c_str() + 5));
                    if (link.empty()) {
                        toast = "⚠️";
                    } else {
                        auto kb = newKb();
                        kb->inlineKeyboard.push_back({makeUrlButton("⭐ Pay", link)});
                        sendPanel(outs, chatId, {"💎", kb});
                    }
                }
            } else if (data == "d2m" || data.rfind("dbuy_", 0) == 0) {
                alert = true;
                std::string key = data == "d2m" ? "" : data.substr(5);
                if (!key.empty() && !store.hasItem(key)) {
                    toast = L(l, "not_now");
                } else if (!store.spendDiamonds(userId, key.empty() ? 1 : X::gemPrice(key))) {
                    toast = X::t(l, "nogems");
                } else {
                    if (key.empty()) {
                        store.addMoney(userId, firstName, 50);
                    } else {
                        store.giveItem(userId, key);
                    }
                    toast = "✅ 💎 " + std::to_string(store.diamonds(userId)) + " | 💰 " + std::to_string(store.balance(userId)) + "$";
                }
            } else if (data == "shield") {
                alert = true;
                int64_t gid = chatId > 0 ? matchOf(userId) : chatId;
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(gid);
                if (it == sessions.end() || !it->second.engine.isMatchActive() || !it->second.engine.isAlivePlayer(userId)) {
                    toast = L(l, "shop_needmatch");
                } else if (!set(gid, "shop")) {
                    toast = L(l, "shop_off");
                } else if (it->second.bought.count({userId, "shield"})) {
                    toast = L(l, "shop_already");
                } else if (!store.spendDiamonds(userId, X::gemPrice("shield"))) {
                    toast = X::t(l, "nogems");
                } else {
                    it->second.bought.insert({userId, "shield"});
                    it->second.engine.addShield(userId);
                    toast = "🛡 ✅";
                }
            } else if (data == "menu_support") {
                Panel p = supportPanel(l, chatId > 0);
                sendPanel(outs, chatId, p);
            } else if (data == "sup_report" && chatId > 0) {
                std::lock_guard<std::mutex> lock(sessionMutex);
                supportPending.insert(userId);
                sendPanel(outs, chatId, {L(l, "support_ask"), nullptr});
            } else if (data.rfind("lang_", 0) == 0 && chatId > 0) {
                int chosen = std::atoi(data.c_str() + 5);
                store.setSetting(userId, "lang", chosen);
                showPanel(outs, chatId, (*msgPtr)->messageId, languagePanel(chatLang(userId)));
                addMainKeyboard(outs, chatId, chatLang(userId), store.isAdmin(userId, username));
            } else if (data.rfind("adm_", 0) == 0) {
                if (chatId > 0 && store.isAdmin(userId, query->from->username.value_or(""))) {
                    adminCallback(data, userId, chatId, (*msgPtr)->messageId, outs, toast, alert);
                } else {
                    toast = "⛔ Admins only.";
                    alert = true;
                }
            } else if (data == "ng_menu") {
                std::string err;
                if (chatId > 0) {
                    toast = L(l, "use_in_group");
                    alert = true;
                } else if (!createLobby(chatId, outs, err)) {
                    toast = err;
                    alert = true;
                } else {
                    toast = L(l, "lobby_opened");
                }
            } else if (data == "menu_shop") {
                sendPanel(outs, chatId, shopPanel(l, userId, chatId > 0, chatId > 0 ? matchOf(userId) : chatId));
            } else if (data == "menu_balance") {
                toast = L(l, "balance", {{"name", firstName}, {"money", std::to_string(store.balance(userId))}});
                alert = true;
            } else if (data == "menu_lb") {
                sendPanel(outs, chatId, {leaderboardText(l), nullptr});
            } else if (data == "menu_help") {
                sendPanel(outs, chatId, {L(l, "help"), communityKeyboard(l)});
            } else if (data == "menu_settings") {
                if (chatId > 0) {
                    toast = L(l, "use_in_group");
                } else if (!isChatAdmin(bot, chatId, userId, username)) {
                    toast = L(l, "only_admin");
                } else if (sendSettings(bot, chatId, userId)) {
                    toast = L(l, "settings_sent");
                } else {
                    toast = L(l, "press_start", {{"bot", botUsername}});
                }
                alert = true;
            } else if (data == "extra_30") {
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(chatId);
                if (it == sessions.end()) {
                    toast = L(l, "no_timer");
                } else {
                    ChatSession& s = it->second;
                    bool lobbyTimer = s.lobbyOpen;
                    bool discussTimer = s.engine.isMatchActive() && s.engine.getPhase() == Phase::DISCUSSION;
                    if (!lobbyTimer && !discussTimer) {
                        toast = L(l, "no_timer");
                        alert = true;
                    } else if (!s.engine.isAlivePlayer(userId)) {
                        toast = L(l, "only_alive");
                        alert = true;
                    } else if (s.remaining >= MAX_TIMER_SECONDS) {
                        toast = L(l, "no_timer");
                    } else {
                        int extra = set(chatId, "extra");
                        s.remaining = std::min(s.remaining + extra, MAX_TIMER_SECONDS);
                        toast = "⏰ +" + std::to_string(extra) + "s";
                        Out e;
                        e.edit = true;
                        e.chatId = chatId;
                        e.msgId = (*msgPtr)->messageId;
                        e.text = lobbyTimer ? lobbyText(s) : discussionText(s);
                        e.kb = lobbyTimer ? lobbyKeyboard(chatId, l) : discussionKeyboard(chatId, l);
                        outs.push_back(e);
                    }
                }
            } else if (data == "disc_skip") {
                bool adm = isChatAdmin(bot, chatId, userId, username);
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(chatId);
                if (!adm) {
                    toast = L(l, "only_admin");
                    alert = true;
                } else if (it == sessions.end() || !it->second.engine.isMatchActive() ||
                           it->second.engine.getPhase() != Phase::DISCUSSION) {
                    toast = L(l, "not_now");
                } else {
                    Out e;
                    e.edit = true;
                    e.chatId = chatId;
                    e.msgId = (*msgPtr)->messageId;
                    e.text = L(l, "discussion_end");
                    outs.push_back(e);
                    enterDecision(it->second, chatId, outs);
                    toast = "⏭️";
                }
            } else if (data == "lobby_leave") {
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(chatId);
                if (it == sessions.end() || !it->second.lobbyOpen) {
                    toast = L(l, "not_now");
                } else {
                    KickResult k = it->second.engine.kickPlayer(userId);
                    if (!k.ok) {
                        toast = L(l, "kick_notin");
                    } else {
                        toast = L(l, "left");
                        Out e;
                        e.edit = true;
                        e.chatId = chatId;
                        e.msgId = (*msgPtr)->messageId;
                        e.text = lobbyText(it->second);
                        e.kb = lobbyKeyboard(chatId, l);
                        outs.push_back(e);
                    }
                }
            } else if (data == "lobby_cancel") {
                bool adm = isChatAdmin(bot, chatId, userId, username);
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(chatId);
                if (!adm) {
                    toast = L(l, "only_admin");
                    alert = true;
                } else if (it == sessions.end() || (!it->second.lobbyOpen && !it->second.engine.isMatchActive())) {
                    toast = L(l, "kick_nogame");
                } else {
                    it->second.lobbyOpen = false;
                    it->second.engine.resetGame();
                    Out e;
                    e.edit = true;
                    e.chatId = chatId;
                    e.msgId = (*msgPtr)->messageId;
                    e.text = L(l, "cancelled");
                    e.kb = groupMenuPanel(l).kb;
                    outs.push_back(e);
                    toast = "🛑";
                }
            } else if (data.rfind("kick_", 0) == 0) {
                int64_t targetId = std::atoll(data.c_str() + 5);
                bool adm = isChatAdmin(bot, chatId, userId, username);
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(chatId);
                if (!adm) {
                    toast = L(l, "only_admin");
                    alert = true;
                } else if (it == sessions.end() || (!it->second.lobbyOpen && !it->second.engine.isMatchActive())) {
                    toast = L(l, "kick_nogame");
                } else {
                    std::string err;
                    if (targetId == 0) {
                        toast = L(l, "kick_notin");
                    } else if (!doKick(it->second, chatId, targetId, outs, err)) {
                        toast = err;
                        alert = true;
                    } else {
                        toast = "🥾";
                        Out e;
                        e.edit = true;
                        e.chatId = chatId;
                        e.msgId = (*msgPtr)->messageId;
                        e.text = "✅ /kick";
                        outs.insert(outs.begin(), e);
                    }
                }
            } else if (data == "join_game") {
                // 1) the bot can only DM people who pressed START in private chat - test it now
                bool canDm = true;
                {
                    bool open = false;
                    {
                        std::lock_guard<std::mutex> lock(sessionMutex);
                        auto it = sessions.find(chatId);
                        open = it != sessions.end() && it->second.lobbyOpen;
                    }
                    if (open) {
                        try {
                            apiSend(bot, userId, L(l, "dm_in"), communityKeyboard(l));
                        } catch (...) {
                            canDm = false;
                        }
                    }
                }
                if (!canDm) {
                    bot.getApi().answerCallbackQuery(query->id, L(l, "press_start", {{"bot", botUsername}}), true);
                    return;
                }
                // 2) now add them
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(chatId);
                if (it == sessions.end() || !it->second.lobbyOpen) {
                    toast = L(l, "not_now");
                } else if (it->second.engine.addPlayer(userId, firstName)) {
                    toast = L(l, "joined");
                    Out e;
                    e.edit = true;
                    e.chatId = chatId;
                    e.msgId = (*msgPtr)->messageId;
                    e.text = lobbyText(it->second);
                    e.kb = lobbyKeyboard(chatId, l);
                    outs.push_back(e);
                } else {
                    toast = L(l, "join_fail");
                }
            } else if (data == "start_match") {
                bool adm = isChatAdmin(bot, chatId, userId, username);
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(chatId);
                if (it == sessions.end()) {
                    toast = L(l, "not_now");
                } else if (!adm && !(set(chatId, "anystart") && it->second.engine.isAlivePlayer(userId))) {
                    // everybody else waits for the countdown (it auto-starts at 0)
                    toast = L(l, "start_admin_only", {{"time", formatTime(it->second.remaining)}});
                    alert = true;
                } else {
                    std::string err;
                    if (tryStartMatch(it->second, chatId, outs, err)) {
                        toast = L(l, "match_started");
                    } else {
                        toast = err;
                        alert = true;
                    }
                }
            } else if (data == "dec_vote" || data == "dec_next") {
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(chatId);
                if (it == sessions.end()) {
                    toast = L(l, "not_now");
                } else {
                    ChatSession& s = it->second;
                    DecisionResult r = s.engine.castDecision(userId, data == "dec_vote");
                    if (!r.accepted) {
                        toast = r.message;
                        alert = true;
                    } else if (r.resolved) {
                        toast = "✅";
                        afterDecision(s, chatId, r, outs);
                    } else {
                        toast = r.message;
                        Out e;
                        e.edit = true;
                        e.chatId = chatId;
                        e.msgId = (*msgPtr)->messageId;
                        e.text = decisionText(s);
                        e.kb = decisionKeyboard(l);
                        outs.push_back(e);
                    }
                }
            } else if (data.rfind("buy_", 0) == 0) {
                // buying works any time; the item waits in the inventory until it is used
                std::string key = data.substr(4);
                int64_t gid = chatId > 0 ? matchOf(userId) : chatId;
                alert = true;
                if (!store.hasItem(key)) {
                    toast = L(l, "not_now");
                } else if (gid != 0 && !set(gid, "shop")) {
                    toast = L(l, "shop_off");
                } else {
                    int cost = store.groupPrice(gid, key);
                    if (!store.buyItem(userId, key, cost)) {
                        toast = L(l, "shop_nomoney", {{"have", std::to_string(store.balance(userId))},
                                                      {"need", std::to_string(cost)}});
                    } else {
                        toast = L(l, "shop_done") + "\n🎒 x" + std::to_string(store.itemCount(userId, key)) +
                                " | 💰 " + std::to_string(store.balance(userId)) + "$";
                        if (chatId > 0) {
                            showPanel(outs, chatId, (*msgPtr)->messageId, shopPanel(l, userId, true, gid));
                        }
                    }
                }
            } else if (data.rfind("use_", 0) == 0) {
                std::string key = data.substr(4);
                // in a group the match is that group; in private chat find the match this player is in
                int64_t gid = chatId > 0 ? matchOf(userId) : chatId;
                {
                    std::lock_guard<std::mutex> lock(sessionMutex);
                    auto it = (gid != 0) ? sessions.find(gid) : sessions.end();
                    alert = true;
                    if (!store.hasItem(key)) {
                        toast = L(l, "not_now");
                    } else if (gid != 0 && !set(gid, "shop")) {
                        toast = L(l, "shop_off");
                    } else if (it == sessions.end() || !it->second.engine.isMatchActive() ||
                               !it->second.engine.isAlivePlayer(userId)) {
                        toast = L(l, "shop_needmatch");
                    } else if (it->second.bought.count(std::make_pair(userId, key)) > 0) {
                        toast = L(l, "shop_already");
                    } else if ((key == "word" || key == "letter") && it->second.engine.isCitizenPlayer(userId)) {
                        // the popup is only visible to the person who tapped
                        toast = L(l, "shop_citizen");
                    } else if (key == "detect" && it->second.engine.pickInnocentName(userId).empty()) {
                        toast = L(l, "shop_nobody");
                    } else if (!store.takeItem(userId, key)) {
                        toast = L(l, "shop_noitem");
                    } else {
                        ChatSession& s = it->second;
                        int gl = s.engine.getLanguage();
                        s.bought.insert(std::make_pair(userId, key));
                        std::string secret;
                        if (key == "word") {
                            secret = L(gl, "secret_word", {{"word", s.engine.revealCitizenWord()}});
                        } else if (key == "letter") {
                            secret = L(gl, "secret_letter", {{"hint", s.engine.revealWordHint()}});
                        } else {
                            secret = L(gl, "secret_detect", {{"name", s.engine.pickInnocentName(userId)}});
                        }
                        Out dm;
                        dm.isDm = true;
                        dm.chatId = userId;
                        dm.text = secret;
                        dm.refundItem = key;
                        dm.groupId = gid;
                        outs.push_back(dm);
                        if (set(gid, "buynote")) {
                            sendPanel(outs, gid, {L(gl, "bought_public"), nullptr});
                        }
                        toast = L(l, "shop_used");
                        alert = false;
                    }
                }
                if (!alert && chatId > 0) {
                    showPanel(outs, chatId, (*msgPtr)->messageId, shopPanel(l, userId, true, gid));
                }
            } else if (data.rfind("vote_", 0) == 0) {
                int target = -1;   // -1 = invalid, 0 = the skip button
                try {
                    target = std::stoi(data.substr(5));
                } catch (...) {
                    target = -1;
                }
                std::lock_guard<std::mutex> lock(sessionMutex);
                auto it = sessions.find(chatId);
                if (it == sessions.end()) {
                    toast = L(l, "not_now");
                } else {
                    ChatSession& s = it->second;
                    VoteResult r = s.engine.castVote(userId, target);
                    if (!r.accepted) {
                        toast = r.feedbackMessage;
                        alert = true;
                    } else if (r.tie || r.skipped || r.roundEnded) {
                        toast = L(l, "vote_ok");
                        afterVote(s, chatId, r, outs);
                    } else {
                        toast = L(l, "vote_ok");
                        s.voteDirty = true;   // the ticker refreshes the list within a second
                    }
                }
            }
        } catch (const std::exception& e) {
            std::cerr << "Callback error: " << e.what() << "\n";
        }

        try {
            bot.getApi().answerCallbackQuery(query->id, toast, alert);
        } catch (...) {
        }
        flush(bot, outs);
    });

    bot.getEvents().onEditedMessage([&bot](TgBot::Message::Ptr message) { moderate(bot, message); });
    bot.getEvents().onAnyMessage([&bot](TgBot::Message::Ptr message) {
        if (message->text.value_or("").rfind("/", 0) == 0) {
            moderate(bot, message);
        }
    });

    // ---- plain chat messages: clues and Mr. White's final guess
    bot.getEvents().onNonCommandMessage([&bot](TgBot::Message::Ptr message) {
        int64_t chatId = message->chat->id;
        if (message->successfulPayment && message->from) {
            const auto& pay = message->successfulPayment;
            int64_t uid = message->from->id;
            int gems = X::orderDiamonds(pay->invoicePayload, uid, pay->totalAmount, pay->currency);
            if (gems > 0 && store.creditPayment(uid, gems, pay->telegramPaymentChargeId)) {
                std::cout << "PAYMENT user=" << uid << " diamonds=" << gems << " charge=" << pay->telegramPaymentChargeId << "\n";
                apiSend(bot, chatId, "✅ +" + std::to_string(gems) + " 💎 (" + std::to_string(store.diamonds(uid)) + ")");
            }
            return;
        }
        if (moderate(bot, message)) {
            return;
        }
        if (chatId > 0) {
            if (!handleUserDm(bot, message)) {
                handleAdminDm(bot, message);   // the panel button, typed answers and stickers from the admin
            }
            return;
        }
        if (!message->from) {
            return;
        }
        int64_t senderId = message->from->id;
        std::string text = message->text.value_or("");
        if (text.empty()) {
            return;
        }

        std::vector<Out> outs;
        {
            std::lock_guard<std::mutex> lock(sessionMutex);
            auto it = sessions.find(chatId);
            if (it == sessions.end() || !it->second.engine.isMatchActive()) {
                return;
            }
            ChatSession& s = it->second;

            if (s.engine.isAwaitingMrWhiteGuess(senderId)) {
                Out o;
                o.chatId = chatId;
                std::string verdict = s.engine.submitMrWhiteGuess(senderId, text);
                o.text = verdict;
                outs.push_back(o);
                addSticker(outs, chatId, winnerStickerKey(s.engine));
                if (s.engine.isMatchActive()) {
                    enterClues(s, chatId, outs);
                } else {
                    flushPayout(s, chatId, outs);
                    Out lb;
                    lb.chatId = chatId;
                    lb.text = L(s.engine.getLanguage(), "gameover");
                    lb.kb = playAgainKeyboard(s.engine.getLanguage());
                    outs.push_back(lb);
                }
            } else if (s.engine.getPhase() == Phase::CLUES && s.engine.getCurrentSpeakerId() == senderId) {
                ClueResult r = s.engine.submitClue(senderId, text);
                if (!r.accepted) {
                    if (!r.message.empty()) {
                        Out o;
                        o.chatId = chatId;
                        o.text = r.message;
                        outs.push_back(o);
                    }
                } else if (r.roundComplete) {
                    enterDiscussion(s, chatId, outs);
                } else {
                    promptCurrentSpeaker(s, chatId, outs);
                }
            }
        }
        flush(bot, outs);
    });

    if (store.adminChatId() != 0) {
        try {
            std::vector<Out> outs;
            addAdminKeyboard(outs, store.adminChatId());
            flush(bot, outs);
        } catch (...) {
        }
    }
    loadStickers();
    std::cout << "IMPOSTERISM bot VERSION " << BOT_VERSION << "\n";
    std::cout << "Stickers loaded: " << getStickerId("start").size() << " (start) - use /setsticker to add more\n";
    std::cout << "Bot online: @" << botUsername << "\n";
    X::start(token, botUsername, store);
    std::thread(tickerLoop, std::ref(bot)).detach();

    try {
        TgBot::TgLongPoll longPoll(bot);
        while (true) {
            try {
                longPoll.start();
            } catch (const std::exception& e) {   // includes TgBot::TgException
                std::cerr << "Polling error: " << e.what() << "\n";
                std::this_thread::sleep_for(std::chrono::seconds(5));
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << "\n";
    }
    return 0;
}
