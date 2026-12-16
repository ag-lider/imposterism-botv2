// Extras: diamonds (Telegram Stars), mini app web server, story texts.
#ifndef EXTRAS_H
#define EXTRAS_H

#include <cstdint>
#include <string>
#include <vector>

class BotStore;

namespace X {

struct Pack { int diamonds; int stars; };
const std::vector<Pack>& packs();
int gemPrice(const std::string& key);   // diamonds needed, 0 = unknown

void start(const std::string& token, BotStore& store);   // starts the web server
std::string webUrl();                                     // "" when no public address is set

std::string invoiceLink(int64_t userId, int pack);       // "" on failure
bool validOrder(const std::string& payload, int64_t userId, long long stars, const std::string& currency);
int orderDiamonds(const std::string& payload, int64_t userId, long long stars, const std::string& currency);
bool refundStars(int64_t userId, const std::string& chargeId);

std::string t(int lang, const std::string& key);          // en, uz, ru (others use en)
bool is(const std::string& text, const std::string& key); // does a bottom button match?
std::string lore(int lang, const std::string& kind);      // start | out | end | story

}  // namespace X
#endif
