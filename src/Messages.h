#ifndef MESSAGES_H
#define MESSAGES_H

#include <string>
#include <vector>
#include <map>

// Every text the bot says lives here with a built-in default.
// The admin can override any of them from Telegram (/setmsg); overrides are saved in
// data/messages.txt, so they survive restarts. Placeholders look like {name}.
namespace Msg {

void load();                                            // read data/messages.txt (call once at startup)

// languages: 0 en, 1 uz, 2 ru, 3 ar, 4 es, 5 fr, 6 tr
int languageCount();
std::string languageName(int lang);
int languageFromCode(const std::string& code);          // Telegram "ru-RU" -> 2, unknown -> English

std::string get(int lang, const std::string& key);      // override if set, else the default
std::string fmt(int lang, const std::string& key,
                const std::map<std::string, std::string>& vars = {});   // get() + fill {placeholders}

bool exists(const std::string& key);
std::string placeholders(const std::string& key);       // e.g. "{name} {round}" ("" if none)
bool isCustom(int lang, const std::string& key);
bool set(int lang, const std::string& key, const std::string& text);   // false if the key is unknown
bool reset(int lang, const std::string& key);                          // back to the default
std::vector<std::string> keys();                        // owner-editable texts

// grouping + friendly names for the admin panel menus
std::vector<std::string> categoryNames();
std::vector<std::string> keysInCategory(int category);
std::string label(const std::string& key);

// "a|b|c" -> {"a","b","c"} (used for the random turn quips)
std::vector<std::string> splitBar(const std::string& text);

}  // namespace Msg

#endif
