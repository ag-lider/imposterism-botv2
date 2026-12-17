// Extras: diamonds (Telegram Stars), mini app web server, story texts.
#ifndef EXTRAS_H
#define EXTRAS_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class BotStore;
namespace TgBot { struct Message; }

namespace X {

struct Pack { int diamonds; int stars; };
std::vector<Pack> packs();
bool setPack(int diamonds, int stars);                    // adds or changes; stars 0 removes
int gemPrice(const std::string& key);   // diamonds needed, 0 = unknown

void start(const std::string& token, const std::string& botName, BotStore& store);   // starts the web server
std::string webUrl();                                     // "" when no public address is set

std::string invoiceLink(int64_t userId, int pack);       // "" on failure
bool validOrder(const std::string& payload, int64_t userId, long long stars, const std::string& currency);
int orderDiamonds(const std::string& payload, int64_t userId, long long stars, const std::string& currency);
void notify(int64_t userId, const std::string& text);    // private message
bool refundStars(int64_t userId, const std::string& chargeId);

std::string t(int lang, const std::string& key);          // en, uz, ru (others use en)
bool is(const std::string& text, const std::string& key); // does a bottom button match?
std::string lore(int lang, const std::string& kind);      // start | out | end | story

bool isJoinOrLeave(const std::shared_ptr<TgBot::Message>& message);
bool hasLink(const std::shared_ptr<TgBot::Message>& message);
bool isBad(const std::string& text);                       // words/badwords.txt
bool editBadWord(const std::string& word, bool add);      // saved in data/badwords.txt
std::string addedBadWords();
bool mute(int64_t chatId, int64_t userId, int minutes);

}  // namespace X
#endif
