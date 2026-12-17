// Arena: online rooms, wagers, chat, profiles, shop, daily tasks and the weekly season.
#ifndef ARENA_H
#define ARENA_H

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>

class BotStore;

namespace arena {

void start(BotStore& store, const std::string& botName);   // also refunds wagers cut off by a restart
// a request from a logged-in mini app user
nlohmann::json handle(const nlohmann::json& q, int64_t uid, const std::string& name);
void tick();   // timeouts, abandoned games, end of season

}  // namespace arena
#endif
