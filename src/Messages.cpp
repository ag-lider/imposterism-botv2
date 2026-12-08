#include "Messages.h"
#include <fstream>
#include <filesystem>
#include <mutex>
#include <sstream>

namespace {

const std::vector<std::string> CODES = {"en", "uz", "ru", "ar", "es", "fr", "tr"};
const std::vector<std::string> NAMES = {"🇬🇧 English", "🇺🇿 O'zbek", "🇷🇺 Русский", "🇸🇦 العربية",
                                        "🇪🇸 Español", "🇫🇷 Français", "🇹🇷 Türkçe"};

const char* const TEXT_EN = R"MSG(
role_citizen|🧑‍🌾 You are a CITIZEN\n\n🔑 Your secret word: {word}\n\n💡 Give a short hint that proves you know it, but don't make it too obvious! Someone here has a DIFFERENT word...
role_spy|🕵️ You are the SPY\n\n🔑 Your word: {word}\n\n🤫 It is close to the others' word, but not the same! Blend in and don't get caught.
role_spy_noword|🕵️ You are the SPY\n\n❓ No word for you this time!\n\n🧠 Study the hints, work out the Citizens' word and blend in.
role_white|👻 You are MR. WHITE\n\n❓ You have NO word!\n\n🎭 Listen carefully and bluff. If you get caught, you still get ONE last guess!
welcome|🕵️ Welcome to IMPOSTERISM!\n✅ I can now send you your secret word.\n👉 Go back to your group and tap Join Game.\n📖 /help shows the rules.\n📞 /support contacts the owner.
help|📖 HOW TO PLAY\n1️⃣ In a group send /newgame.\n2️⃣ Press START in my private chat once, then tap Join (3+ players).\n3️⃣ I DM you a role: Citizen, Spy or Mr. White.\n4️⃣ On your turn send a hint of 1-3 words (admins can change the limit).\n5️⃣ Discuss, then choose: vote now or another round.\n6️⃣ Vote out the impostors.\n🏆 Winners earn money, more in long games. Spend it in the Shop.\n⚙️ Group admins: /settings and /kick <number from the speaking order>.
lobby_title|🕵️ IMPOSTERISM 🕵️
lobby_footer|⏱️ Auto-start in {time}\n👉 First press START in the bot's private chat, then tap Join.
start_admin_only|⏳ Only an admin can start early. Auto-start in {time}!
lobby_closed|😴 Lobby closed: not enough players. /newgame to try again.
cancelled|🛑 Game cancelled. /newgame to start a new one.
match_started|🎬 Match started! Check your private messages 🤫
round_start|🔔 ROUND {round} 🔔\nOne at a time. Choose wisely...\n\n{order}
turn_prompt|🎤 Round {round} - 👉 {name}, {quip}\n✍️ Send a hint of 1-{words} words ({seconds}s).
turn_quips|the spotlight is on you! 🔦|your move! 🎯|no pressure... 😏|make it count! ✨
skipped|⏰ {name} fell asleep and was skipped!
discussion|💬 Discussion time: {time}\n🗣️ Accuse, defend, bluff!
discussion_end|⏰ Discussion time is over.
decision_title|🚨 Do you know who the impostor is?\n{status}
tie|⚖️ It's a TIE! Vote again.
vote_skipped|⏭️ Skip won: nobody leaves. Round {round}: give more clues!
btn_voteskip|⏭️ Not sure? Skip
role_name_spy|a SPY 🕵️
role_name_citizen|just a CITIZEN 😬
eliminated|💥 {name} was eliminated and was {role}!
continues|🔥 The game continues! Round {round}.
white_prompt|👻 {name} was MR. WHITE!\n{name}, ONE last chance: type the Citizens' word now! ({seconds}s) ✍️
white_correct|🎉👻 Mr. White guessed '{word}'! MR. WHITE WINS! 🏆
white_wrong_over|❌ Wrong guess! The word was NOT '{guess}'.
white_wrong_continue|❌ Wrong guess! Mr. White is out. Round {round} begins.
white_timeout|⏰ {name} ran out of time!
vote_timeout|⏰ Voting time is up with no clear winner, nobody leaves. Round {round}.
win_citizens|🎉🏆 All impostors caught! CITIZENS WIN!\n\n🔑 Citizen word: {word}\n🕵️ Spy word: {spy_word}
win_impostors|💀😈 IMPOSTORS WIN!\n\n🔑 Citizen word: {word}\n🕵️ Spy word: {spy_word}
payout|💰 +{reward}$ for each winner: {names}\nCheck /balance, spend it in /shop 🛒
bought_public|🛒 Someone just used a secret advantage... 👀
lobby_players|👥 Players ({count}/{max}):
lobby_need|⏳ Need {n} more player(s).
lobby_ready|✅ Ready to start!
roles_auto|🎭 Roles: Auto
roles_manual|🎭 Roles: 🕵️ {spies}, 👻 {whites} (needs {min}+ players)
err_running|A match is already running.
err_players|You need at least {min} players.
err_nowords|No words available.
order_title|🎤 Speaking order:
clue_toomany|⚠️ {name}, maximum {words} words! Try again.
clue_long|⚠️ {name}, that hint is too long.
clue_secret|⚠️ {name}, you can't say your secret word!
no_clue|(no hint)
recap_title|📝 All hints so far:
not_now|Not available right now.
only_alive|Only living players of this match can do that.
recorded|Your answer was recorded.
poll_now|🗳️ VOTE NOW ({yes} vs {no}).
poll_next|🔄 Another round ({yes} vs {no}). Round {round}!
poll_status|🗳️ Vote: {yes} | 🔄 Round: {no} | ⏳ Waiting: {wait}
vote_status|🕵️ Who is the impostor? Tap a name!\n🗳️ Votes: {voted}/{alive}
vote_already|You have already voted!
vote_invalid|Choose a living player.
vote_self|You can't vote for yourself!
vote_ok|Vote counted!
vote_closed|🔒 Voting closed.
kick_notin|That player is not in the game.
kick_nogame|There is no game here.
kick_wait|Wait until Mr. White's guess is finished.
kick_out|That player is already out.
kick_who|👢 Who should be kicked?
kicked|🥾 {name} was kicked by an admin.
players_title|👥 Players:
lb_empty|📭 Leaderboard is empty.
lb_title|🏆 All-time leaderboard:
hint_letter|starts with '{first}', letters: {count}
time_left|⏱️ Time left: {time}
btn_join|🙋 Join
btn_start|🚀 Start now
btn_leave|🚪 Leave
btn_cancel|🛑 Cancel
btn_settings|⚙️ Settings
btn_openbot|🤖 Open the bot (press START)
btn_votenow|🗳️ Vote now
btn_nextround|🔄 Next round
btn_skip|⏭️ Skip to poll
btn_newgame|🎮 New game
btn_playagain|🔁 Play again
btn_shop|🛒 Shop
btn_money|💰 My money
btn_board|🏆 Leaderboard
btn_help|📖 How to play
btn_support|📞 Support
btn_language|🌐 Language
btn_community|🎮 Join our game group
btn_contact|💬 Message the owner
btn_report|📝 Send a complaint or idea
menu_title|🕵️ IMPOSTERISM\n\nTap a button 👇
gameover|🏁 Game over - what next?
idle_cancel|😴 No hints for 2 rounds, game cancelled.
dm_fail|Could not DM {name}. Open @{bot} and press START!
shop_title|🛒 SHOP\nBuy any time, use during a match. Only you see the answer 🤫
shop_reward|🏆 Win: +{reward}$ (more than {after} rounds: +{long}$)
shop_off|🛒 The shop is turned off here.
item_word|🔓 Reveal the secret word
item_letter|🔤 First letter + length
item_detect|🕵️ Detector: one innocent player
balance|💰 {name}, you have {money}$
secret_word|🔓 The Citizens' word is: {word}
secret_letter|🔤 The Citizens' word {hint}
secret_detect|🕵️ {name} is NOT an impostor.
shop_needmatch|You can use items during a match, while you are alive.
shop_already|You already used this in this match.
shop_citizen|You're a Citizen, you already know the word!
shop_nobody|Nobody left to reveal.
shop_nomoney|Not enough money: you have {have}$, need {need}$.
shop_done|Added to your items 🎒
shop_use|🎒 Use
shop_noitem|You don't own this item. Buy it first.
shop_used|Used! Check your private chat.
only_admin|⛔ Only group admins can do that.
use_in_group|Use this in a group chat.
lobby_already|A lobby is already open, tap Join!
lobby_opened|Lobby opened!
joined|You joined!
join_fail|Already joined, or the lobby is full.
left|You left the lobby.
press_start|First open @{bot}, press START, then tap Join again.
dm_in|✅ You're in! Your secret word will arrive here.
no_timer|No timer can be extended now.
added|⏰ +{n}s! Time left: {time}
settings_sent|⚙️ I sent the settings to your private chat.
choose_language|🌐 Choose your language:
keyboard_ready|👇 Use these buttons any time.
community|🎮 Looking for players? Join our game group!
support|📞 SUPPORT\n\n👑 Bot owner: @ag_lider\nQuestions, complaints or ideas? Choose below.
support_ask|✍️ Write your message now. It goes to the owner with your name. /cancel to stop.
support_sent|✅ Sent to the owner. Thank you!
support_fail|⚠️ Couldn't send it. Message @ag_lider directly.
support_wait|⏳ Please wait a minute before sending another.
)MSG";

const char* const TEXT_UZ = R"MSG(
role_citizen|🧑‍🌾 Siz FUQAROSIZ\n\n🔑 Maxfiy so'zingiz: {word}\n\n💡 So'zni bilishingizni isbotlaydigan qisqa ishora bering, lekin juda oshkor qilmang! Kimdadir BOSHQA so'z bor...
role_spy|🕵️ Siz JOSUSSIZ\n\n🔑 So'zingiz: {word}\n\n🤫 U boshqalarning so'ziga yaqin, lekin bir xil emas! Sezdirmang.
role_spy_noword|🕵️ Siz JOSUSSIZ\n\n❓ Bu safar sizga so'z yo'q!\n\n🧠 Ishoralarni kuzating, fuqarolar so'zini toping va sezdirmang.
role_white|👻 Siz MR. WHITESIZ\n\n❓ Sizda so'z YO'Q!\n\n🎭 Diqqat bilan tinglang va aldang. Ushlansangiz ham BITTA oxirgi taxminingiz bor!
welcome|🕵️ IMPOSTERISMga xush kelibsiz!\n✅ Endi maxfiy so'zingizni yubora olaman.\n👉 Guruhga qaytib, Qo'shilish tugmasini bosing.\n📖 /help - qoidalar.\n📞 /support - egasi bilan aloqa.
help|📖 QANDAY O'YNALADI\n1️⃣ Guruhda /newgame yuboring.\n2️⃣ Botning shaxsiy chatida START bosing, so'ng Qo'shiling (3+ o'yinchi).\n3️⃣ Sizga rol yuboriladi: Fuqaro, Josus yoki Mr. White.\n4️⃣ Navbatingizda 1-3 so'zli ishora yozing (admin o'zgartira oladi).\n5️⃣ Muhokama qiling, so'ng tanlang: ovoz berish yoki yana raund.\n6️⃣ Josuslarni ovoz bilan chiqaring.\n🏆 G'oliblar pul oladi, uzun o'yinda ko'proq. Do'konda sarflang.\n⚙️ Adminlar: /settings va /kick <navbatdagi raqam>.
lobby_title|🕵️ IMPOSTERISM 🕵️
lobby_footer|⏱️ O'yin {time} dan keyin boshlanadi\n👉 Avval bot chatida START bosing, keyin Qo'shiling.
start_admin_only|⏳ Faqat admin oldin boshlay oladi. {time} qoldi!
lobby_closed|😴 Lobbi yopildi: o'yinchi yetarli emas. /newgame
cancelled|🛑 O'yin bekor qilindi. Yangisi: /newgame
match_started|🎬 O'yin boshlandi! Shaxsiy xabarlarni tekshiring 🤫
round_start|🔔 {round}-RAUND 🔔\nNavbat bilan. O'ylab yozing...\n\n{order}
turn_prompt|🎤 {round}-raund - 👉 {name}, {quip}\n✍️ 1-{words} so'zli ishora yozing ({seconds} soniya).
turn_quips|navbat sizda! 🔦|yurish sizniki! 🎯|shoshmang... 😏|bilganingizni ko'rsating! ✨
skipped|⏰ {name} uxlab qoldi, navbat o'tdi!
discussion|💬 Muhokama: {time}\n🗣️ Ayblang, himoyalaning!
discussion_end|⏰ Muhokama tugadi.
decision_title|🚨 Josus kimligini bildingizmi?\n{status}
tie|⚖️ DURANG! Qayta ovoz bering.
vote_skipped|⏭️ O'tkazib yuborish g'alaba qildi: hech kim chiqmaydi. {round}-raund: yana ishora bering!
btn_voteskip|⏭️ Ishonchim yo'q: o'tkazish
role_name_spy|JOSUS 🕵️
role_name_citizen|oddiy FUQARO 😬
eliminated|💥 {name} o'yindan chiqdi. U {role} edi!
continues|🔥 O'yin davom etadi! {round}-raund.
white_prompt|👻 {name} MR. WHITE edi!\n{name}, oxirgi imkon: fuqarolar so'zini yozing! ({seconds} s) ✍️
white_correct|🎉👻 Mr. White '{word}' so'zini topdi! U G'OLIB! 🏆
white_wrong_over|❌ Noto'g'ri! So'z '{guess}' emas edi.
white_wrong_continue|❌ Noto'g'ri! Mr. White chiqdi. {round}-raund.
white_timeout|⏰ {name} ulgurmadi!
vote_timeout|⏰ Ovoz vaqti tugadi, hech kim chiqmadi. {round}-raund.
win_citizens|🎉🏆 Barcha josuslar topildi! FUQAROLAR G'ALABASI!\n\n🔑 Fuqaro so'zi: {word}\n🕵️ Josus so'zi: {spy_word}
win_impostors|💀😈 JOSUSLAR G'ALABASI!\n\n🔑 Fuqaro so'zi: {word}\n🕵️ Josus so'zi: {spy_word}
payout|💰 Har bir g'olibga +{reward}$: {names}\n/balance va /shop 🛒
bought_public|🛒 Kimdir maxfiy ustunlikdan foydalandi... 👀
lobby_players|👥 O'yinchilar ({count}/{max}):
lobby_need|⏳ Yana {n} o'yinchi kerak.
lobby_ready|✅ Boshlashga tayyor!
roles_auto|🎭 Rollar: Avto
roles_manual|🎭 Rollar: 🕵️ {spies}, 👻 {whites} ({min}+ o'yinchi)
err_running|O'yin allaqachon ketmoqda.
err_players|Kamida {min} o'yinchi kerak.
err_nowords|So'zlar topilmadi.
order_title|🎤 Gapirish navbati:
clue_toomany|⚠️ {name}, ko'pi bilan {words} so'z! Qayta yozing.
clue_long|⚠️ {name}, ishora juda uzun.
clue_secret|⚠️ {name}, maxfiy so'zni aytib bo'lmaydi!
no_clue|(ishora yo'q)
recap_title|📝 Barcha ishoralar:
not_now|Hozir mumkin emas.
only_alive|Faqat o'yindagi tirik o'yinchilar uchun.
recorded|Javobingiz qabul qilindi.
poll_now|🗳️ OVOZ BERAMIZ ({yes} : {no}).
poll_next|🔄 Yana raund ({yes} : {no}). {round}-raund!
poll_status|🗳️ Ovoz: {yes} | 🔄 Raund: {no} | ⏳ Kutilmoqda: {wait}
vote_status|🕵️ Josus kim? Ismni bosing!\n🗳️ Ovozlar: {voted}/{alive}
vote_already|Siz ovoz berib bo'lgansiz!
vote_invalid|Tirik o'yinchini tanlang.
vote_self|O'zingizga ovoz berolmaysiz!
vote_ok|Ovoz qabul qilindi!
vote_closed|🔒 Ovoz berish yopildi.
kick_notin|Bu o'yinchi o'yinda emas.
kick_nogame|O'yin yo'q.
kick_wait|Mr. White taxmini tugashini kuting.
kick_out|Bu o'yinchi allaqachon chiqqan.
kick_who|👢 Kimni chiqaramiz?
kicked|🥾 {name} admin tomonidan chiqarildi.
players_title|👥 O'yinchilar:
lb_empty|📭 Reyting bo'sh.
lb_title|🏆 Umumiy reyting:
hint_letter|'{first}' bilan boshlanadi, harflar: {count}
time_left|⏱️ Qolgan vaqt: {time}
btn_join|🙋 Qo'shilish
btn_start|🚀 Boshlash
btn_leave|🚪 Chiqish
btn_cancel|🛑 Bekor qilish
btn_settings|⚙️ Sozlamalar
btn_openbot|🤖 Botni ochish (START)
btn_votenow|🗳️ Ovoz berish
btn_nextround|🔄 Yana raund
btn_skip|⏭️ O'tkazib yuborish
btn_newgame|🎮 Yangi o'yin
btn_playagain|🔁 Yana o'ynash
btn_shop|🛒 Do'kon
btn_money|💰 Pulim
btn_board|🏆 Reyting
btn_help|📖 Qoidalar
btn_support|📞 Yordam
btn_language|🌐 Til
btn_community|🎮 O'yin guruhimizga qo'shiling
btn_contact|💬 Egasiga yozish
btn_report|📝 Shikoyat yoki taklif
menu_title|🕵️ IMPOSTERISM\n\nTugmani bosing 👇
gameover|🏁 O'yin tugadi. Endi nima?
idle_cancel|😴 2 raund ishora yo'q, o'yin bekor qilindi.
dm_fail|{name}ga yozib bo'lmadi. @{bot}da START bosing!
shop_title|🛒 DO'KON\nIstalgan vaqtda oling, o'yinda ishlating. Javobni faqat siz ko'rasiz 🤫
shop_reward|🏆 G'alaba: +{reward}$ ({after} raunddan ko'p: +{long}$)
shop_off|🛒 Bu yerda do'kon o'chirilgan.
item_word|🔓 Maxfiy so'zni ochish
item_letter|🔤 Birinchi harf + uzunlik
item_detect|🕵️ Detektor: bitta aybsiz
balance|💰 {name}, sizda {money}$
secret_word|🔓 Fuqarolar so'zi: {word}
secret_letter|🔤 Fuqarolar so'zi {hint}
secret_detect|🕵️ {name} josus EMAS.
shop_needmatch|Buyumni faqat o'yin paytida, tirik bo'lsangiz ishlata olasiz.
shop_already|Bu o'yinda buni allaqachon ishlatgansiz.
shop_citizen|Siz fuqarosiz, so'zni bilasiz!
shop_nobody|Ochadigan odam qolmadi.
shop_nomoney|Pul yetmaydi: sizda {have}$, kerak {need}$.
shop_done|Buyumlaringizga qo'shildi 🎒
shop_use|🎒 Ishlatish
shop_noitem|Sizda bu buyum yo'q. Avval sotib oling.
shop_used|Ishlatildi! Shaxsiy chatni qarang.
only_admin|⛔ Faqat guruh adminlari uchun.
use_in_group|Buni guruhda ishlating.
lobby_already|Lobbi ochiq, qo'shiling!
lobby_opened|Lobbi ochildi!
joined|Qo'shildingiz!
join_fail|Qo'shilgansiz yoki joy yo'q.
left|Lobbidan chiqdingiz.
press_start|Avval @{bot}da START bosing, keyin qayta qo'shiling.
dm_in|✅ Qo'shildingiz! Maxfiy so'z shu yerga keladi.
no_timer|Hozir vaqt qo'shib bo'lmaydi.
added|⏰ +{n} s! Qoldi: {time}
settings_sent|⚙️ Sozlamalar shaxsiy chatga yuborildi.
choose_language|🌐 Tilni tanlang:
keyboard_ready|👇 Tugmalardan foydalaning.
community|🎮 O'yinchi izlayapsizmi? Guruhimizga qo'shiling!
support|📞 YORDAM\n\n👑 Bot egasi: @ag_lider\nSavol, shikoyat yoki taklif? Tanlang.
support_ask|✍️ Xabaringizni yozing. Egasiga ismingiz bilan boradi. Bekor: /cancel
support_sent|✅ Egasiga yuborildi. Rahmat!
support_fail|⚠️ Yuborilmadi. @ag_lider ga yozing.
support_wait|⏳ Yana yuborishdan oldin bir daqiqa kuting.
)MSG";

const char* const TEXT_RU = R"MSG(
role_citizen|🧑‍🌾 Вы МИРНЫЙ ЖИТЕЛЬ\n\n🔑 Ваше секретное слово: {word}\n\n💡 Дайте короткую подсказку, но не слишком очевидную! У кого-то здесь ДРУГОЕ слово...
role_spy|🕵️ Вы ШПИОН\n\n🔑 Ваше слово: {word}\n\n🤫 Оно похоже на слово остальных, но не то же самое! Не попадитесь.
role_spy_noword|🕵️ Вы ШПИОН\n\n❓ В этот раз слова нет!\n\n🧠 Изучайте подсказки, угадайте слово мирных и не выдайте себя.
role_white|👻 Вы МИСТЕР УАЙТ\n\n❓ У вас НЕТ слова!\n\n🎭 Слушайте и блефуйте. Если вас поймают, будет ОДНА последняя попытка!
welcome|🕵️ Добро пожаловать в IMPOSTERISM!\n✅ Теперь я могу прислать вам секретное слово.\n👉 Вернитесь в группу и нажмите «Войти».\n📖 /help - правила.\n📞 /support - связь с владельцем.
help|📖 КАК ИГРАТЬ\n1️⃣ В группе отправьте /newgame.\n2️⃣ Нажмите START в личном чате бота, затем «Войти» (от 3 игроков).\n3️⃣ Бот пришлёт роль: Мирный, Шпион или Мистер Уайт.\n4️⃣ В свой ход напишите подсказку из 1-3 слов (админы меняют лимит).\n5️⃣ Обсудите и выберите: голосовать или ещё раунд.\n6️⃣ Выгоните самозванцев.\n🏆 Победители получают деньги, в долгой игре больше. Тратьте в магазине.\n⚙️ Админам: /settings и /kick <номер из очереди>.
lobby_title|🕵️ IMPOSTERISM 🕵️
lobby_footer|⏱️ Автостарт через {time}\n👉 Сначала нажмите START в чате бота, затем «Войти».
start_admin_only|⏳ Начать раньше может только админ. Старт через {time}!
lobby_closed|😴 Лобби закрыто: мало игроков. /newgame
cancelled|🛑 Игра отменена. Новая: /newgame
match_started|🎬 Игра началась! Проверьте личные сообщения 🤫
round_start|🔔 РАУНД {round} 🔔\nПо очереди. Выбирайте с умом...\n\n{order}
turn_prompt|🎤 Раунд {round} - 👉 {name}, {quip}\n✍️ Подсказка из 1-{words} слов ({seconds} сек).
turn_quips|ваш выход! 🔦|ваш ход! 🎯|без давления... 😏|покажите класс! ✨
skipped|⏰ {name} уснул и пропускает ход!
discussion|💬 Обсуждение: {time}\n🗣️ Обвиняйте, защищайтесь!
discussion_end|⏰ Обсуждение окончено.
decision_title|🚨 Знаете, кто самозванец?\n{status}
tie|⚖️ НИЧЬЯ! Голосуем снова.
vote_skipped|⏭️ Пропуск победил: никто не выбывает. Раунд {round}: дайте ещё подсказки!
btn_voteskip|⏭️ Не уверен: пропустить
role_name_spy|ШПИОН 🕵️
role_name_citizen|обычный МИРНЫЙ 😬
eliminated|💥 {name} выбывает. Роль: {role}!
continues|🔥 Игра продолжается! Раунд {round}.
white_prompt|👻 {name} был МИСТЕРОМ УАЙТОМ!\n{name}, последний шанс: напишите слово мирных! ({seconds} с) ✍️
white_correct|🎉👻 Мистер Уайт угадал '{word}'! ОН ПОБЕДИЛ! 🏆
white_wrong_over|❌ Неверно! Это не '{guess}'.
white_wrong_continue|❌ Неверно! Мистер Уайт выбыл. Раунд {round}.
white_timeout|⏰ {name} не успел!
vote_timeout|⏰ Время вышло, никто не выбывает. Раунд {round}.
win_citizens|🎉🏆 Самозванцы пойманы! ПОБЕДА МИРНЫХ!\n\n🔑 Слово мирных: {word}\n🕵️ Слово шпиона: {spy_word}
win_impostors|💀😈 ПОБЕДА САМОЗВАНЦЕВ!\n\n🔑 Слово мирных: {word}\n🕵️ Слово шпиона: {spy_word}
payout|💰 +{reward}$ каждому победителю: {names}\n/balance и /shop 🛒
bought_public|🛒 Кто-то использовал секретное преимущество... 👀
lobby_players|👥 Игроки ({count}/{max}):
lobby_need|⏳ Нужно ещё игроков: {n}.
lobby_ready|✅ Можно начинать!
roles_auto|🎭 Роли: Авто
roles_manual|🎭 Роли: 🕵️ {spies}, 👻 {whites} (от {min} игроков)
err_running|Игра уже идёт.
err_players|Нужно минимум игроков: {min}.
err_nowords|Нет слов.
order_title|🎤 Очередь:
clue_toomany|⚠️ {name}, максимум слов: {words}! Ещё раз.
clue_long|⚠️ {name}, слишком длинно.
clue_secret|⚠️ {name}, нельзя называть своё слово!
no_clue|(нет подсказки)
recap_title|📝 Все подсказки:
not_now|Сейчас недоступно.
only_alive|Только для живых игроков этой игры.
recorded|Ответ принят.
poll_now|🗳️ ГОЛОСУЕМ ({yes} : {no}).
poll_next|🔄 Ещё раунд ({yes} : {no}). Раунд {round}!
poll_status|🗳️ Голосовать: {yes} | 🔄 Раунд: {no} | ⏳ Ждём: {wait}
vote_status|🕵️ Кто самозванец? Нажмите имя!\n🗳️ Голоса: {voted}/{alive}
vote_already|Вы уже голосовали!
vote_invalid|Выберите живого игрока.
vote_self|Нельзя голосовать за себя!
vote_ok|Голос принят!
vote_closed|🔒 Голосование закрыто.
kick_notin|Этого игрока нет в игре.
kick_nogame|Здесь нет игры.
kick_wait|Дождитесь ответа Мистера Уайта.
kick_out|Этот игрок уже выбыл.
kick_who|👢 Кого выгнать?
kicked|🥾 Админ выгнал игрока {name}.
players_title|👥 Игроки:
lb_empty|📭 Таблица пуста.
lb_title|🏆 Таблица лидеров:
hint_letter|начинается на '{first}', букв: {count}
time_left|⏱️ Осталось: {time}
btn_join|🙋 Войти
btn_start|🚀 Начать
btn_leave|🚪 Выйти
btn_cancel|🛑 Отмена
btn_settings|⚙️ Настройки
btn_openbot|🤖 Открыть бота (START)
btn_votenow|🗳️ Голосовать
btn_nextround|🔄 Ещё раунд
btn_skip|⏭️ К опросу
btn_newgame|🎮 Новая игра
btn_playagain|🔁 Ещё раз
btn_shop|🛒 Магазин
btn_money|💰 Мои деньги
btn_board|🏆 Лидеры
btn_help|📖 Правила
btn_support|📞 Поддержка
btn_language|🌐 Язык
btn_community|🎮 Наша игровая группа
btn_contact|💬 Написать владельцу
btn_report|📝 Жалоба или идея
menu_title|🕵️ IMPOSTERISM\n\nНажмите кнопку 👇
gameover|🏁 Игра окончена. Что дальше?
idle_cancel|😴 2 раунда без подсказок, игра отменена.
dm_fail|Не могу написать {name}. Откройте @{bot} и нажмите START!
shop_title|🛒 МАГАЗИН\nПокупайте когда угодно, используйте в игре. Ответ видите только вы 🤫
shop_reward|🏆 Победа: +{reward}$ (больше {after} раундов: +{long}$)
shop_off|🛒 Магазин здесь отключён.
item_word|🔓 Открыть секретное слово
item_letter|🔤 Первая буква + длина
item_detect|🕵️ Детектор: один невиновный
balance|💰 {name}, у вас {money}$
secret_word|🔓 Слово мирных: {word}
secret_letter|🔤 Слово мирных {hint}
secret_detect|🕵️ {name} НЕ самозванец.
shop_needmatch|Предметы можно использовать во время игры, пока вы живы.
shop_already|Вы уже использовали это в этой игре.
shop_citizen|Вы мирный и уже знаете слово!
shop_nobody|Некого раскрывать.
shop_nomoney|Мало денег: есть {have}$, нужно {need}$.
shop_done|Добавлено в ваши предметы 🎒
shop_use|🎒 Использовать
shop_noitem|У вас нет этого предмета. Сначала купите.
shop_used|Использовано! Смотрите личный чат.
only_admin|⛔ Только для админов группы.
use_in_group|Используйте это в группе.
lobby_already|Лобби уже открыто, входите!
lobby_opened|Лобби открыто!
joined|Вы в игре!
join_fail|Вы уже в игре или мест нет.
left|Вы вышли.
press_start|Сначала нажмите START в @{bot}, потом снова «Войти».
dm_in|✅ Вы в игре! Слово придёт сюда.
no_timer|Сейчас нельзя добавить время.
added|⏰ +{n} с! Осталось: {time}
settings_sent|⚙️ Настройки отправлены в личку.
choose_language|🌐 Выберите язык:
keyboard_ready|👇 Пользуйтесь кнопками.
community|🎮 Ищете игроков? Заходите в нашу группу!
support|📞 ПОДДЕРЖКА\n\n👑 Владелец бота: @ag_lider\nВопросы, жалобы, идеи? Выберите ниже.
support_ask|✍️ Напишите сообщение. Владелец увидит ваше имя. Отмена: /cancel
support_sent|✅ Отправлено владельцу. Спасибо!
support_fail|⚠️ Не отправлено. Напишите @ag_lider.
support_wait|⏳ Подождите минуту.
)MSG";

const char* const TEXT_AR = R"MSG(
role_citizen|🧑‍🌾 أنت مواطن\n\n🔑 كلمتك السرية: {word}\n\n💡 أعطِ تلميحاً قصيراً يثبت أنك تعرفها دون أن تكشفها! أحدهم لديه كلمة مختلفة...
role_spy|🕵️ أنت الجاسوس\n\n🔑 كلمتك: {word}\n\n🤫 إنها قريبة من كلمة الآخرين لكنها ليست نفسها! لا تنكشف.
role_spy_noword|🕵️ أنت الجاسوس\n\n❓ لا توجد كلمة لك هذه المرة!\n\n🧠 ادرس التلميحات واكتشف كلمة المواطنين ولا تنكشف.
role_white|👻 أنت السيد وايت\n\n❓ ليس لديك أي كلمة!\n\n🎭 استمع جيداً وتظاهر. إن انكشفت فلديك تخمين أخير واحد!
welcome|🕵️ مرحباً في IMPOSTERISM!\n✅ يمكنني الآن إرسال كلمتك السرية.\n👉 عد إلى مجموعتك واضغط انضمام.\n📖 /help للقواعد.\n📞 /support للتواصل مع المالك.
help|📖 طريقة اللعب\n1️⃣ أرسل /newgame في المجموعة.\n2️⃣ اضغط START في الخاص ثم انضم (3 لاعبين فأكثر).\n3️⃣ يصلك دورك: مواطن أو جاسوس أو السيد وايت.\n4️⃣ في دورك أرسل تلميحاً من 1-3 كلمات (يمكن للمشرف تغيير الحد).\n5️⃣ ناقشوا ثم اختاروا: التصويت أو جولة أخرى.\n6️⃣ صوّتوا لإخراج المحتالين.\n🏆 الفائزون يكسبون المال وأكثر في الألعاب الطويلة.\n⚙️ للمشرفين: /settings و /kick <رقم من ترتيب الكلام>.
lobby_title|🕵️ IMPOSTERISM 🕵️
lobby_footer|⏱️ البدء التلقائي بعد {time}\n👉 اضغط START في خاص البوت أولاً ثم انضم.
start_admin_only|⏳ المشرف فقط يمكنه البدء مبكراً. البدء بعد {time}!
lobby_closed|😴 أُغلقت الغرفة: اللاعبون غير كافين. /newgame
cancelled|🛑 أُلغيت اللعبة. لعبة جديدة: /newgame
match_started|🎬 بدأت اللعبة! تفقد رسائلك الخاصة 🤫
round_start|🔔 الجولة {round} 🔔\nواحداً تلو الآخر. اختر بحكمة...\n\n{order}
turn_prompt|🎤 الجولة {round} - 👉 {name}، {quip}\n✍️ أرسل تلميحاً من 1-{words} كلمات ({seconds} ث).
turn_quips|الأضواء عليك! 🔦|دورك! 🎯|بلا ضغط... 😏|أبهرنا! ✨
skipped|⏰ {name} تأخر وتم تخطيه!
discussion|💬 وقت النقاش: {time}\n🗣️ اتهم ودافع!
discussion_end|⏰ انتهى وقت النقاش.
decision_title|🚨 هل عرفتم من المحتال؟\n{status}
tie|⚖️ تعادل! صوّتوا من جديد.
vote_skipped|⏭️ فاز التخطي: لا أحد يخرج. الجولة {round}: أعطوا المزيد من التلميحات!
btn_voteskip|⏭️ لست متأكداً: تخطَّ
role_name_spy|جاسوس 🕵️
role_name_citizen|مجرد مواطن 😬
eliminated|💥 خرج {name} وكان {role}!
continues|🔥 اللعبة مستمرة! الجولة {round}.
white_prompt|👻 {name} كان السيد وايت!\n{name}، فرصة أخيرة: اكتب كلمة المواطنين! ({seconds} ث) ✍️
white_correct|🎉👻 السيد وايت خمّن '{word}'! لقد فاز! 🏆
white_wrong_over|❌ تخمين خاطئ! الكلمة ليست '{guess}'.
white_wrong_continue|❌ خطأ! خرج السيد وايت. الجولة {round}.
white_timeout|⏰ انتهى وقت {name}!
vote_timeout|⏰ انتهى التصويت دون حسم، لا أحد يخرج. الجولة {round}.
win_citizens|🎉🏆 انكشف كل المحتالين! فاز المواطنون!\n\n🔑 كلمة المواطنين: {word}\n🕵️ كلمة الجاسوس: {spy_word}
win_impostors|💀😈 فاز المحتالون!\n\n🔑 كلمة المواطنين: {word}\n🕵️ كلمة الجاسوس: {spy_word}
payout|💰 +{reward}$ لكل فائز: {names}\n/balance و /shop 🛒
bought_public|🛒 استخدم أحدهم ميزة سرية... 👀
lobby_players|👥 اللاعبون ({count}/{max}):
lobby_need|⏳ نحتاج {n} لاعبين إضافيين.
lobby_ready|✅ جاهزون للبدء!
roles_auto|🎭 الأدوار: تلقائي
roles_manual|🎭 الأدوار: 🕵️ {spies}، 👻 {whites} ({min}+ لاعبين)
err_running|هناك لعبة جارية.
err_players|تحتاج {min} لاعبين على الأقل.
err_nowords|لا توجد كلمات.
order_title|🎤 ترتيب الكلام:
clue_toomany|⚠️ {name}، الحد {words} كلمات! حاول مجدداً.
clue_long|⚠️ {name}، التلميح طويل جداً.
clue_secret|⚠️ {name}، لا تقل كلمتك السرية!
no_clue|(بلا تلميح)
recap_title|📝 كل التلميحات:
not_now|غير متاح الآن.
only_alive|للاعبين الأحياء فقط.
recorded|تم تسجيل إجابتك.
poll_now|🗳️ التصويت الآن ({yes} مقابل {no}).
poll_next|🔄 جولة أخرى ({yes} مقابل {no}). الجولة {round}!
poll_status|🗳️ تصويت: {yes} | 🔄 جولة: {no} | ⏳ انتظار: {wait}
vote_status|🕵️ من المحتال؟ اضغط على اسم!\n🗳️ الأصوات: {voted}/{alive}
vote_already|لقد صوّتَّ بالفعل!
vote_invalid|اختر لاعباً حياً.
vote_self|لا يمكنك التصويت لنفسك!
vote_ok|تم احتساب صوتك!
vote_closed|🔒 أُغلق التصويت.
kick_notin|هذا اللاعب ليس في اللعبة.
kick_nogame|لا توجد لعبة.
kick_wait|انتظر تخمين السيد وايت.
kick_out|هذا اللاعب خرج بالفعل.
kick_who|👢 من تريد طرده؟
kicked|🥾 طرد المشرف {name}.
players_title|👥 اللاعبون:
lb_empty|📭 لوحة الصدارة فارغة.
lb_title|🏆 لوحة الصدارة:
hint_letter|تبدأ بـ '{first}'، الحروف: {count}
time_left|⏱️ الوقت المتبقي: {time}
btn_join|🙋 انضمام
btn_start|🚀 ابدأ الآن
btn_leave|🚪 مغادرة
btn_cancel|🛑 إلغاء
btn_settings|⚙️ الإعدادات
btn_openbot|🤖 افتح البوت (START)
btn_votenow|🗳️ صوّت الآن
btn_nextround|🔄 جولة أخرى
btn_skip|⏭️ تخطَّ للتصويت
btn_newgame|🎮 لعبة جديدة
btn_playagain|🔁 العب مجدداً
btn_shop|🛒 المتجر
btn_money|💰 رصيدي
btn_board|🏆 الصدارة
btn_help|📖 طريقة اللعب
btn_support|📞 الدعم
btn_language|🌐 اللغة
btn_community|🎮 انضم لمجموعة اللعب
btn_contact|💬 راسل المالك
btn_report|📝 شكوى أو اقتراح
menu_title|🕵️ IMPOSTERISM\n\nاضغط زراً 👇
gameover|🏁 انتهت اللعبة. ماذا بعد؟
idle_cancel|😴 لا تلميحات لجولتين، أُلغيت اللعبة.
dm_fail|تعذرت مراسلة {name}. افتح @{bot} واضغط START!
shop_title|🛒 المتجر\nاشترِ في أي وقت واستخدم أثناء اللعبة. وحدك ترى الإجابة 🤫
shop_reward|🏆 الفوز: +{reward}$ (أكثر من {after} جولات: +{long}$)
shop_off|🛒 المتجر مغلق هنا.
item_word|🔓 كشف الكلمة السرية
item_letter|🔤 الحرف الأول + الطول
item_detect|🕵️ كاشف: لاعب بريء
balance|💰 {name}، رصيدك {money}$
secret_word|🔓 كلمة المواطنين: {word}
secret_letter|🔤 كلمة المواطنين {hint}
secret_detect|🕵️ {name} ليس محتالاً.
shop_needmatch|يمكنك استخدام الأغراض أثناء اللعبة وأنت حي.
shop_already|استخدمت هذا بالفعل في هذه اللعبة.
shop_citizen|أنت مواطن وتعرف الكلمة!
shop_nobody|لا أحد لكشفه.
shop_nomoney|الرصيد لا يكفي: لديك {have}$ والمطلوب {need}$.
shop_done|أضيف إلى أغراضك 🎒
shop_use|🎒 استخدام
shop_noitem|لا تملك هذا الغرض. اشترِه أولاً.
shop_used|تم الاستخدام! تفقد الخاص.
only_admin|⛔ للمشرفين فقط.
use_in_group|استخدم هذا في مجموعة.
lobby_already|الغرفة مفتوحة، انضم!
lobby_opened|فُتحت الغرفة!
joined|انضممت!
join_fail|انضممت سابقاً أو الغرفة ممتلئة.
left|غادرت الغرفة.
press_start|افتح @{bot} واضغط START ثم انضم مجدداً.
dm_in|✅ انضممت! ستصلك كلمتك هنا.
no_timer|لا يمكن إضافة وقت الآن.
added|⏰ +{n} ث! المتبقي: {time}
settings_sent|⚙️ أرسلت الإعدادات إلى الخاص.
choose_language|🌐 اختر لغتك:
keyboard_ready|👇 استخدم هذه الأزرار.
community|🎮 تبحث عن لاعبين؟ انضم لمجموعتنا!
support|📞 الدعم\n\n👑 مالك البوت: @ag_lider\nسؤال أو شكوى أو اقتراح؟ اختر.
support_ask|✍️ اكتب رسالتك. تصل للمالك مع اسمك. للإلغاء /cancel
support_sent|✅ أُرسلت للمالك. شكراً!
support_fail|⚠️ تعذر الإرسال. راسل @ag_lider.
support_wait|⏳ انتظر دقيقة.
)MSG";

const char* const TEXT_ES = R"MSG(
role_citizen|🧑‍🌾 Eres CIUDADANO\n\n🔑 Tu palabra secreta: {word}\n\n💡 Da una pista corta sin que sea demasiado obvia. ¡Alguien tiene OTRA palabra!
role_spy|🕵️ Eres el ESPÍA\n\n🔑 Tu palabra: {word}\n\n🤫 Se parece a la de los demás, pero no es igual. ¡Que no te pillen!
role_spy_noword|🕵️ Eres el ESPÍA\n\n❓ ¡Esta vez no tienes palabra!\n\n🧠 Estudia las pistas, deduce la palabra y disimula.
role_white|👻 Eres MR. WHITE\n\n❓ ¡No tienes palabra!\n\n🎭 Escucha y finge. Si te pillan, ¡tienes UN último intento!
welcome|🕵️ ¡Bienvenido a IMPOSTERISM!\n✅ Ya puedo enviarte tu palabra secreta.\n👉 Vuelve al grupo y toca Unirme.\n📖 /help para las reglas.\n📞 /support para contactar al dueño.
help|📖 CÓMO JUGAR\n1️⃣ En un grupo envía /newgame.\n2️⃣ Pulsa START en mi chat privado y únete (3+ jugadores).\n3️⃣ Recibes un rol: Ciudadano, Espía o Mr. White.\n4️⃣ En tu turno da una pista de 1-3 palabras (los admins cambian el límite).\n5️⃣ Debatan y elijan: votar u otra ronda.\n6️⃣ Expulsen a los impostores.\n🏆 Los ganadores cobran, más en partidas largas.\n⚙️ Admins: /settings y /kick <número del orden de turno>.
lobby_title|🕵️ IMPOSTERISM 🕵️
lobby_footer|⏱️ Empieza en {time}\n👉 Primero pulsa START en el chat del bot y luego únete.
start_admin_only|⏳ Solo un admin puede empezar antes. ¡Faltan {time}!
lobby_closed|😴 Sala cerrada: faltan jugadores. /newgame
cancelled|🛑 Partida cancelada. Nueva: /newgame
match_started|🎬 ¡Empezó la partida! Revisa tus mensajes privados 🤫
round_start|🔔 RONDA {round} 🔔\nPor turnos. Elige bien...\n\n{order}
turn_prompt|🎤 Ronda {round} - 👉 {name}, {quip}\n✍️ Pista de 1-{words} palabras ({seconds}s).
turn_quips|¡te toca brillar! 🔦|¡tu turno! 🎯|sin presión... 😏|¡aprovéchalo! ✨
skipped|⏰ ¡{name} se durmió y pierde el turno!
discussion|💬 Debate: {time}\n🗣️ ¡Acusa y defiéndete!
discussion_end|⏰ Fin del debate.
decision_title|🚨 ¿Sabes quién es el impostor?\n{status}
tie|⚖️ ¡EMPATE! Voten otra vez.
vote_skipped|⏭️ Ganó saltar: nadie sale. Ronda {round}: ¡den más pistas!
btn_voteskip|⏭️ No estoy seguro: saltar
role_name_spy|un ESPÍA 🕵️
role_name_citizen|solo un CIUDADANO 😬
eliminated|💥 ¡{name} fue eliminado y era {role}!
continues|🔥 ¡Sigue el juego! Ronda {round}.
white_prompt|👻 ¡{name} era MR. WHITE!\n{name}, última oportunidad: escribe la palabra ({seconds}s) ✍️
white_correct|🎉👻 ¡Mr. White adivinó '{word}'! ¡GANA! 🏆
white_wrong_over|❌ ¡Fallo! La palabra NO era '{guess}'.
white_wrong_continue|❌ ¡Fallo! Mr. White sale. Ronda {round}.
white_timeout|⏰ ¡{name} se quedó sin tiempo!
vote_timeout|⏰ Se acabó el tiempo y nadie sale. Ronda {round}.
win_citizens|🎉🏆 ¡GANAN LOS CIUDADANOS!\n\n🔑 Palabra: {word}\n🕵️ Palabra del espía: {spy_word}
win_impostors|💀😈 ¡GANAN LOS IMPOSTORES!\n\n🔑 Palabra: {word}\n🕵️ Palabra del espía: {spy_word}
payout|💰 +{reward}$ por ganador: {names}\n/balance y /shop 🛒
bought_public|🛒 Alguien usó una ventaja secreta... 👀
lobby_players|👥 Jugadores ({count}/{max}):
lobby_need|⏳ Faltan {n} jugador(es).
lobby_ready|✅ ¡Listos!
roles_auto|🎭 Roles: Auto
roles_manual|🎭 Roles: 🕵️ {spies}, 👻 {whites} (mín. {min})
err_running|Ya hay una partida.
err_players|Se necesitan {min} jugadores.
err_nowords|No hay palabras.
order_title|🎤 Orden de turno:
clue_toomany|⚠️ {name}, ¡máximo {words} palabras!
clue_long|⚠️ {name}, pista demasiado larga.
clue_secret|⚠️ {name}, ¡no digas tu palabra!
no_clue|(sin pista)
recap_title|📝 Pistas:
not_now|No disponible ahora.
only_alive|Solo jugadores vivos.
recorded|Respuesta guardada.
poll_now|🗳️ A VOTAR ({yes} vs {no}).
poll_next|🔄 Otra ronda ({yes} vs {no}). ¡Ronda {round}!
poll_status|🗳️ Votar: {yes} | 🔄 Ronda: {no} | ⏳ Faltan: {wait}
vote_status|🕵️ ¿Quién es el impostor?\n🗳️ Votos: {voted}/{alive}
vote_already|¡Ya votaste!
vote_invalid|Elige un jugador vivo.
vote_self|¡No puedes votarte!
vote_ok|¡Voto contado!
vote_closed|🔒 Votación cerrada.
kick_notin|Ese jugador no está.
kick_nogame|No hay partida.
kick_wait|Espera a Mr. White.
kick_out|Ese jugador ya salió.
kick_who|👢 ¿A quién expulsar?
kicked|🥾 {name} fue expulsado.
players_title|👥 Jugadores:
lb_empty|📭 Clasificación vacía.
lb_title|🏆 Clasificación:
hint_letter|empieza por '{first}', letras: {count}
time_left|⏱️ Quedan: {time}
btn_join|🙋 Unirme
btn_start|🚀 Empezar
btn_leave|🚪 Salir
btn_cancel|🛑 Cancelar
btn_settings|⚙️ Ajustes
btn_openbot|🤖 Abrir el bot (START)
btn_votenow|🗳️ Votar
btn_nextround|🔄 Otra ronda
btn_skip|⏭️ Saltar
btn_newgame|🎮 Nueva partida
btn_playagain|🔁 Otra vez
btn_shop|🛒 Tienda
btn_money|💰 Mi dinero
btn_board|🏆 Clasificación
btn_help|📖 Reglas
btn_support|📞 Soporte
btn_language|🌐 Idioma
btn_community|🎮 Únete a nuestro grupo
btn_contact|💬 Escribir al dueño
btn_report|📝 Queja o idea
menu_title|🕵️ IMPOSTERISM\n\nToca un botón 👇
gameover|🏁 Fin. ¿Y ahora?
idle_cancel|😴 2 rondas sin pistas, partida cancelada.
dm_fail|No pude escribir a {name}. Abre @{bot} y pulsa START.
shop_title|🛒 TIENDA\nCompra cuando quieras, usa en la partida. Solo tú ves la respuesta 🤫
shop_reward|🏆 Victoria: +{reward}$ (más de {after} rondas: +{long}$)
shop_off|🛒 La tienda está desactivada.
item_word|🔓 Revelar la palabra
item_letter|🔤 Primera letra + longitud
item_detect|🕵️ Detector: un inocente
balance|💰 {name}, tienes {money}$
secret_word|🔓 La palabra es: {word}
secret_letter|🔤 La palabra {hint}
secret_detect|🕵️ {name} NO es impostor.
shop_needmatch|Usa objetos durante la partida, mientras sigas vivo.
shop_already|Ya lo usaste en esta partida.
shop_citizen|Eres ciudadano, ya la sabes.
shop_nobody|No queda nadie.
shop_nomoney|Sin saldo: tienes {have}$, cuesta {need}$.
shop_done|Añadido a tus objetos 🎒
shop_use|🎒 Usar
shop_noitem|No tienes este objeto. Cómpralo primero.
shop_used|¡Usado! Mira tu chat privado.
only_admin|⛔ Solo admins del grupo.
use_in_group|Úsalo en un grupo.
lobby_already|Ya hay sala, ¡únete!
lobby_opened|¡Sala abierta!
joined|¡Te uniste!
join_fail|Ya estás o está llena.
left|Saliste.
press_start|Abre @{bot}, pulsa START y vuelve a unirte.
dm_in|✅ ¡Dentro! Tu palabra llegará aquí.
no_timer|Ahora no se puede añadir tiempo.
added|⏰ +{n}s. Quedan {time}
settings_sent|⚙️ Te envié los ajustes en privado.
choose_language|🌐 Elige tu idioma:
keyboard_ready|👇 Usa estos botones.
community|🎮 ¿Buscas jugadores? ¡Únete a nuestro grupo!
support|📞 SOPORTE\n\n👑 Dueño del bot: @ag_lider\n¿Dudas, quejas o ideas?
support_ask|✍️ Escribe tu mensaje. Llegará con tu nombre. /cancel para salir.
support_sent|✅ Enviado. ¡Gracias!
support_fail|⚠️ No se pudo. Escribe a @ag_lider.
support_wait|⏳ Espera un minuto.
)MSG";

const char* const TEXT_FR = R"MSG(
role_citizen|🧑‍🌾 Tu es CITOYEN\n\n🔑 Ton mot secret : {word}\n\n💡 Donne un indice court, mais pas trop évident ! Quelqu'un a un AUTRE mot...
role_spy|🕵️ Tu es l'ESPION\n\n🔑 Ton mot : {word}\n\n🤫 Il est proche de celui des autres, mais différent ! Ne te fais pas prendre.
role_spy_noword|🕵️ Tu es l'ESPION\n\n❓ Pas de mot cette fois !\n\n🧠 Étudie les indices, devine le mot et fonds-toi dans le groupe.
role_white|👻 Tu es MR. WHITE\n\n❓ Tu n'as AUCUN mot !\n\n🎭 Écoute et bluffe. Si tu es démasqué, il te reste UN essai !
welcome|🕵️ Bienvenue dans IMPOSTERISM !\n✅ Je peux maintenant t'envoyer ton mot secret.\n👉 Retourne dans le groupe et touche Rejoindre.\n📖 /help pour les règles.\n📞 /support pour contacter le propriétaire.
help|📖 COMMENT JOUER\n1️⃣ Dans un groupe, envoie /newgame.\n2️⃣ Appuie sur START en privé puis rejoins (3 joueurs min.).\n3️⃣ Tu reçois un rôle : Citoyen, Espion ou Mr. White.\n4️⃣ À ton tour, donne un indice de 1 à 3 mots (réglable par les admins).\n5️⃣ Discutez puis choisissez : voter ou un autre tour.\n6️⃣ Éliminez les imposteurs.\n🏆 Les gagnants sont payés, davantage si la partie est longue.\n⚙️ Admins : /settings et /kick <numéro de l'ordre de parole>.
lobby_title|🕵️ IMPOSTERISM 🕵️
lobby_footer|⏱️ Début dans {time}\n👉 Appuie d'abord sur START en privé, puis rejoins.
start_admin_only|⏳ Seul un admin peut lancer avant. Début dans {time} !
lobby_closed|😴 Salon fermé : pas assez de joueurs. /newgame
cancelled|🛑 Partie annulée. Nouvelle : /newgame
match_started|🎬 C'est parti ! Regarde tes messages privés 🤫
round_start|🔔 TOUR {round} 🔔\nChacun son tour. Choisis bien...\n\n{order}
turn_prompt|🎤 Tour {round} - 👉 {name}, {quip}\n✍️ Indice de 1 à {words} mots ({seconds}s).
turn_quips|à toi de jouer ! 🔦|ton tour ! 🎯|sans pression... 😏|fais-le bien ! ✨
skipped|⏰ {name} s'est endormi, tour passé !
discussion|💬 Discussion : {time}\n🗣️ Accusez, défendez-vous !
discussion_end|⏰ Discussion terminée.
decision_title|🚨 Savez-vous qui est l'imposteur ?\n{status}
tie|⚖️ ÉGALITÉ ! Revotez.
vote_skipped|⏭️ « Passer » l'emporte : personne ne sort. Tour {round} : donnez d'autres indices !
btn_voteskip|⏭️ Pas sûr : passer
role_name_spy|un ESPION 🕵️
role_name_citizen|un simple CITOYEN 😬
eliminated|💥 {name} est éliminé et c'était {role} !
continues|🔥 La partie continue ! Tour {round}.
white_prompt|👻 {name} était MR. WHITE !\n{name}, dernière chance : écris le mot ({seconds}s) ✍️
white_correct|🎉👻 Mr. White a trouvé '{word}' ! IL GAGNE ! 🏆
white_wrong_over|❌ Raté ! Le mot n'était PAS '{guess}'.
white_wrong_continue|❌ Raté ! Mr. White sort. Tour {round}.
white_timeout|⏰ {name} n'a plus de temps !
vote_timeout|⏰ Temps écoulé, personne ne sort. Tour {round}.
win_citizens|🎉🏆 LES CITOYENS GAGNENT !\n\n🔑 Mot : {word}\n🕵️ Mot de l'espion : {spy_word}
win_impostors|💀😈 LES IMPOSTEURS GAGNENT !\n\n🔑 Mot : {word}\n🕵️ Mot de l'espion : {spy_word}
payout|💰 +{reward}$ par gagnant : {names}\n/balance et /shop 🛒
bought_public|🛒 Quelqu'un a utilisé un avantage secret... 👀
lobby_players|👥 Joueurs ({count}/{max}) :
lobby_need|⏳ Il manque {n} joueur(s).
lobby_ready|✅ Prêt à démarrer !
roles_auto|🎭 Rôles : Auto
roles_manual|🎭 Rôles : 🕵️ {spies}, 👻 {whites} (min. {min})
err_running|Une partie est déjà en cours.
err_players|Il faut au moins {min} joueurs.
err_nowords|Aucun mot disponible.
order_title|🎤 Ordre de parole :
clue_toomany|⚠️ {name}, {words} mots maximum !
clue_long|⚠️ {name}, indice trop long.
clue_secret|⚠️ {name}, ne dis pas ton mot !
no_clue|(aucun indice)
recap_title|📝 Tous les indices :
not_now|Indisponible pour le moment.
only_alive|Réservé aux joueurs en vie.
recorded|Réponse enregistrée.
poll_now|🗳️ ON VOTE ({yes} contre {no}).
poll_next|🔄 Encore un tour ({yes} contre {no}). Tour {round} !
poll_status|🗳️ Voter : {yes} | 🔄 Tour : {no} | ⏳ Attente : {wait}
vote_status|🕵️ Qui est l'imposteur ?\n🗳️ Votes : {voted}/{alive}
vote_already|Tu as déjà voté !
vote_invalid|Choisis un joueur en vie.
vote_self|Pas pour toi-même !
vote_ok|Vote compté !
vote_closed|🔒 Vote clos.
kick_notin|Ce joueur n'est pas là.
kick_nogame|Pas de partie.
kick_wait|Attends Mr. White.
kick_out|Ce joueur est déjà sorti.
kick_who|👢 Qui expulser ?
kicked|🥾 {name} a été expulsé.
players_title|👥 Joueurs :
lb_empty|📭 Classement vide.
lb_title|🏆 Classement :
hint_letter|commence par '{first}', lettres : {count}
time_left|⏱️ Reste : {time}
btn_join|🙋 Rejoindre
btn_start|🚀 Démarrer
btn_leave|🚪 Quitter
btn_cancel|🛑 Annuler
btn_settings|⚙️ Réglages
btn_openbot|🤖 Ouvrir le bot (START)
btn_votenow|🗳️ Voter
btn_nextround|🔄 Tour suivant
btn_skip|⏭️ Passer
btn_newgame|🎮 Nouvelle partie
btn_playagain|🔁 Rejouer
btn_shop|🛒 Boutique
btn_money|💰 Mon argent
btn_board|🏆 Classement
btn_help|📖 Règles
btn_support|📞 Assistance
btn_language|🌐 Langue
btn_community|🎮 Rejoins notre groupe
btn_contact|💬 Écrire au propriétaire
btn_report|📝 Plainte ou idée
menu_title|🕵️ IMPOSTERISM\n\nTouche un bouton 👇
gameover|🏁 Partie terminée. Et maintenant ?
idle_cancel|😴 2 tours sans indice, partie annulée.
dm_fail|Impossible d'écrire à {name}. Ouvre @{bot} et appuie sur START !
shop_title|🛒 BOUTIQUE\nAchète quand tu veux, utilise pendant la partie. Toi seul vois la réponse 🤫
shop_reward|🏆 Victoire : +{reward}$ (plus de {after} tours : +{long}$)
shop_off|🛒 La boutique est désactivée.
item_word|🔓 Révéler le mot
item_letter|🔤 Première lettre + longueur
item_detect|🕵️ Détecteur : un innocent
balance|💰 {name}, tu as {money}$
secret_word|🔓 Le mot est : {word}
secret_letter|🔤 Le mot {hint}
secret_detect|🕵️ {name} n'est PAS un imposteur.
shop_needmatch|Utilise tes objets pendant une partie, tant que tu es en vie.
shop_already|Déjà utilisé dans cette partie.
shop_citizen|Tu es citoyen, tu connais le mot !
shop_nobody|Personne à révéler.
shop_nomoney|Pas assez : {have}$, il faut {need}$.
shop_done|Ajouté à tes objets 🎒
shop_use|🎒 Utiliser
shop_noitem|Tu n'as pas cet objet. Achète-le d'abord.
shop_used|Utilisé ! Regarde en privé.
only_admin|⛔ Réservé aux admins.
use_in_group|À utiliser dans un groupe.
lobby_already|Un salon est ouvert, rejoins !
lobby_opened|Salon ouvert !
joined|Tu as rejoint !
join_fail|Déjà inscrit ou complet.
left|Tu as quitté.
press_start|Ouvre @{bot}, appuie sur START puis rejoins.
dm_in|✅ Inscrit ! Ton mot arrivera ici.
no_timer|Impossible d'ajouter du temps.
added|⏰ +{n}s. Reste {time}
settings_sent|⚙️ Réglages envoyés en privé.
choose_language|🌐 Choisis ta langue :
keyboard_ready|👇 Utilise ces boutons.
community|🎮 Besoin de joueurs ? Rejoins notre groupe !
support|📞 ASSISTANCE\n\n👑 Propriétaire : @ag_lider\nQuestions, plaintes ou idées ?
support_ask|✍️ Écris ton message. Il part avec ton nom. /cancel pour annuler.
support_sent|✅ Envoyé. Merci !
support_fail|⚠️ Échec. Écris à @ag_lider.
support_wait|⏳ Attends une minute.
)MSG";

const char* const TEXT_TR = R"MSG(
role_citizen|🧑‍🌾 Sen VATANDAŞSIN\n\n🔑 Gizli kelimen: {word}\n\n💡 Kısa bir ipucu ver ama çok belli etme! Birinin kelimesi FARKLI...
role_spy|🕵️ Sen CASUSSUN\n\n🔑 Kelimen: {word}\n\n🤫 Diğerlerininkine yakın ama aynı değil! Yakalanma.
role_spy_noword|🕵️ Sen CASUSSUN\n\n❓ Bu sefer kelimen yok!\n\n🧠 İpuçlarını incele, kelimeyi bul ve belli etme.
role_white|👻 Sen MR. WHITE'sın\n\n❓ Kelimen YOK!\n\n🎭 Dikkatle dinle ve blöf yap. Yakalanırsan SON bir tahmin hakkın var!
welcome|🕵️ IMPOSTERISM'e hoş geldin!\n✅ Artık gizli kelimeni gönderebilirim.\n👉 Gruba dön ve Katıl'a dokun.\n📖 /help kurallar.\n📞 /support sahibiyle iletişim.
help|📖 NASIL OYNANIR\n1️⃣ Grupta /newgame gönder.\n2️⃣ Özel sohbette START'a bas, sonra katıl (en az 3 kişi).\n3️⃣ Rolün gelir: Vatandaş, Casus veya Mr. White.\n4️⃣ Sıranda 1-3 kelimelik ipucu yaz (yönetici sınırı değiştirebilir).\n5️⃣ Tartışın, sonra seçin: oylama mı yeni tur mu.\n6️⃣ Sahtekârları oyla at.\n🏆 Kazananlar para alır, uzun oyunda daha fazla.\n⚙️ Yöneticiler: /settings ve /kick <konuşma sırası numarası>.
lobby_title|🕵️ IMPOSTERISM 🕵️
lobby_footer|⏱️ {time} sonra başlıyor\n👉 Önce bot sohbetinde START'a bas, sonra katıl.
start_admin_only|⏳ Erken başlatmayı yalnızca yönetici yapar. Kalan {time}!
lobby_closed|😴 Lobi kapandı: yeterli oyuncu yok. /newgame
cancelled|🛑 Oyun iptal edildi. Yenisi: /newgame
match_started|🎬 Oyun başladı! Özel mesajlarına bak 🤫
round_start|🔔 TUR {round} 🔔\nSırayla. Akıllıca seç...\n\n{order}
turn_prompt|🎤 Tur {round} - 👉 {name}, {quip}\n✍️ 1-{words} kelimelik ipucu yaz ({seconds} sn).
turn_quips|sahne senin! 🔦|sıra sende! 🎯|baskı yok... 😏|göster kendini! ✨
skipped|⏰ {name} uyuyakaldı, sıra geçti!
discussion|💬 Tartışma: {time}\n🗣️ Suçla, savun!
discussion_end|⏰ Tartışma bitti.
decision_title|🚨 Sahtekârı buldunuz mu?\n{status}
tie|⚖️ BERABERE! Tekrar oy verin.
vote_skipped|⏭️ Pas geçmek kazandı: kimse çıkmadı. Tur {round}: daha fazla ipucu verin!
btn_voteskip|⏭️ Emin değilim: pas
role_name_spy|CASUS 🕵️
role_name_citizen|sadece VATANDAŞ 😬
eliminated|💥 {name} elendi ve {role} idi!
continues|🔥 Oyun sürüyor! Tur {round}.
white_prompt|👻 {name} MR. WHITE idi!\n{name}, son şans: kelimeyi yaz ({seconds} sn) ✍️
white_correct|🎉👻 Mr. White '{word}' dedi ve KAZANDI! 🏆
white_wrong_over|❌ Yanlış! Kelime '{guess}' değildi.
white_wrong_continue|❌ Yanlış! Mr. White çıktı. Tur {round}.
white_timeout|⏰ {name} süreyi aştı!
vote_timeout|⏰ Süre doldu, kimse çıkmadı. Tur {round}.
win_citizens|🎉🏆 VATANDAŞLAR KAZANDI!\n\n🔑 Kelime: {word}\n🕵️ Casus kelimesi: {spy_word}
win_impostors|💀😈 SAHTEKÂRLAR KAZANDI!\n\n🔑 Kelime: {word}\n🕵️ Casus kelimesi: {spy_word}
payout|💰 Her kazanana +{reward}$: {names}\n/balance ve /shop 🛒
bought_public|🛒 Birisi gizli bir avantaj kullandı... 👀
lobby_players|👥 Oyuncular ({count}/{max}):
lobby_need|⏳ {n} oyuncu daha gerekli.
lobby_ready|✅ Başlamaya hazır!
roles_auto|🎭 Roller: Otomatik
roles_manual|🎭 Roller: 🕵️ {spies}, 👻 {whites} (en az {min})
err_running|Zaten bir oyun var.
err_players|En az {min} oyuncu gerekli.
err_nowords|Kelime yok.
order_title|🎤 Konuşma sırası:
clue_toomany|⚠️ {name}, en fazla {words} kelime!
clue_long|⚠️ {name}, ipucu çok uzun.
clue_secret|⚠️ {name}, gizli kelimeni söyleyemezsin!
no_clue|(ipucu yok)
recap_title|📝 Tüm ipuçları:
not_now|Şu an mümkün değil.
only_alive|Yalnızca hayattaki oyuncular.
recorded|Cevabın alındı.
poll_now|🗳️ OYLAMA ({yes} - {no}).
poll_next|🔄 Yeni tur ({yes} - {no}). Tur {round}!
poll_status|🗳️ Oylama: {yes} | 🔄 Tur: {no} | ⏳ Bekleyen: {wait}
vote_status|🕵️ Sahtekâr kim?\n🗳️ Oylar: {voted}/{alive}
vote_already|Zaten oy verdin!
vote_invalid|Hayattaki birini seç.
vote_self|Kendine oy veremezsin!
vote_ok|Oy sayıldı!
vote_closed|🔒 Oylama kapandı.
kick_notin|Bu oyuncu oyunda değil.
kick_nogame|Oyun yok.
kick_wait|Mr. White'ı bekle.
kick_out|Bu oyuncu zaten çıktı.
kick_who|👢 Kim atılsın?
kicked|🥾 {name} yönetici tarafından atıldı.
players_title|👥 Oyuncular:
lb_empty|📭 Liste boş.
lb_title|🏆 Lider tablosu:
hint_letter|'{first}' ile başlar, harf: {count}
time_left|⏱️ Kalan: {time}
btn_join|🙋 Katıl
btn_start|🚀 Başlat
btn_leave|🚪 Ayrıl
btn_cancel|🛑 İptal
btn_settings|⚙️ Ayarlar
btn_openbot|🤖 Botu aç (START)
btn_votenow|🗳️ Oyla
btn_nextround|🔄 Yeni tur
btn_skip|⏭️ Atla
btn_newgame|🎮 Yeni oyun
btn_playagain|🔁 Tekrar oyna
btn_shop|🛒 Mağaza
btn_money|💰 Param
btn_board|🏆 Sıralama
btn_help|📖 Kurallar
btn_support|📞 Destek
btn_language|🌐 Dil
btn_community|🎮 Oyun grubumuza katıl
btn_contact|💬 Sahibine yaz
btn_report|📝 Şikâyet veya öneri
menu_title|🕵️ IMPOSTERISM\n\nBir düğmeye dokun 👇
gameover|🏁 Oyun bitti. Sırada ne var?
idle_cancel|😴 2 tur ipucu yok, oyun iptal.
dm_fail|{name} kişisine yazılamadı. @{bot} açıp START'a bas!
shop_title|🛒 MAĞAZA\nİstediğin zaman al, oyunda kullan. Cevabı yalnız sen görürsün 🤫
shop_reward|🏆 Galibiyet: +{reward}$ ({after} turdan fazla: +{long}$)
shop_off|🛒 Mağaza burada kapalı.
item_word|🔓 Gizli kelimeyi aç
item_letter|🔤 İlk harf + uzunluk
item_detect|🕵️ Dedektör: bir masum
balance|💰 {name}, paran {money}$
secret_word|🔓 Kelime: {word}
secret_letter|🔤 Kelime {hint}
secret_detect|🕵️ {name} sahtekâr DEĞİL.
shop_needmatch|Eşyaları oyun sırasında, hayattayken kullanabilirsin.
shop_already|Bunu bu oyunda zaten kullandın.
shop_citizen|Vatandaşsın, kelimeyi biliyorsun!
shop_nobody|Açılacak kimse yok.
shop_nomoney|Yetersiz: {have}$ var, {need}$ gerek.
shop_done|Eşyalarına eklendi 🎒
shop_use|🎒 Kullan
shop_noitem|Bu eşya sende yok. Önce satın al.
shop_used|Kullanıldı! Özel sohbete bak.
only_admin|⛔ Yalnızca grup yöneticileri.
use_in_group|Bunu grupta kullan.
lobby_already|Lobi açık, katıl!
lobby_opened|Lobi açıldı!
joined|Katıldın!
join_fail|Zaten katıldın ya da dolu.
left|Ayrıldın.
press_start|Önce @{bot} açıp START'a bas, sonra katıl.
dm_in|✅ Katıldın! Kelimen buraya gelecek.
no_timer|Şu an süre eklenemez.
added|⏰ +{n} sn! Kalan {time}
settings_sent|⚙️ Ayarlar özelden gönderildi.
choose_language|🌐 Dilini seç:
keyboard_ready|👇 Bu düğmeleri kullan.
community|🎮 Oyuncu mu arıyorsun? Grubumuza katıl!
support|📞 DESTEK\n\n👑 Bot sahibi: @ag_lider\nSoru, şikâyet veya öneri mi var?
support_ask|✍️ Mesajını yaz. Adınla sahibine gider. İptal: /cancel
support_sent|✅ Gönderildi. Teşekkürler!
support_fail|⚠️ Gönderilemedi. @ag_lider'e yaz.
support_wait|⏳ Bir dakika bekle.
)MSG";

struct Meta {
    const char* key;
    int category;
    const char* label;
};

const std::vector<Meta>& metas() {
    static const std::vector<Meta> list = {
        {"lobby_title", 0, "Lobby header (/newgame)"},
        {"lobby_footer", 0, "Lobby countdown + hints"},
        {"start_admin_only", 0, "Non-admin pressed Start"},
        {"lobby_closed", 0, "Lobby closed (too few players)"},
        {"cancelled", 0, "Game cancelled (/stop)"},
        {"match_started", 0, "Match started"},
        {"role_citizen", 1, "Citizen's secret DM"},
        {"role_spy", 1, "Spy's DM (with word)"},
        {"role_spy_noword", 1, "Spy's DM (no word)"},
        {"role_white", 1, "Mr. White's DM"},
        {"round_start", 2, "Round announcement"},
        {"turn_prompt", 2, "Player's turn prompt"},
        {"turn_quips", 2, "Random turn lines (split by |)"},
        {"skipped", 2, "Player skipped (too slow)"},
        {"discussion", 3, "Discussion timer"},
        {"discussion_end", 3, "Discussion over"},
        {"decision_title", 3, "Vote now / next round poll"},
        {"tie", 4, "Vote tie"},
        {"vote_skipped", 4, "Skip button won the vote"},
        {"btn_voteskip", 4, "Skip button under the vote list"},
        {"role_name_spy", 4, "Word for 'spy' in results"},
        {"role_name_citizen", 4, "Word for 'citizen' in results"},
        {"eliminated", 4, "Player eliminated"},
        {"continues", 4, "Next round begins"},
        {"white_prompt", 4, "Mr. White caught - last guess"},
        {"white_correct", 4, "Mr. White guessed right"},
        {"white_wrong_over", 4, "Mr. White wrong - game over"},
        {"white_wrong_continue", 4, "Mr. White wrong - continues"},
        {"white_timeout", 4, "Mr. White too slow"},
        {"vote_timeout", 4, "Voting time is up"},
        {"win_citizens", 5, "Citizens win"},
        {"win_impostors", 5, "Impostors win"},
        {"payout", 5, "Winners paid"},
        {"bought_public", 5, "Anonymous purchase notice"},
        {"welcome", 6, "/start welcome"},
        {"help", 6, "/help text"},
    };
    return list;
}

std::mutex mtx;
std::map<std::string, std::string> overrides;   // "key" (English) or "key@uz"

std::string unescape(const std::string& s);

const std::vector<std::map<std::string, std::string>>& tables() {
    static const std::vector<std::map<std::string, std::string>> all = [] {
        const char* const raw[] = {TEXT_EN, TEXT_UZ, TEXT_RU, TEXT_AR, TEXT_ES, TEXT_FR, TEXT_TR};
        std::vector<std::map<std::string, std::string>> out(7);
        for (int i = 0; i < 7; ++i) {
            std::istringstream in(raw[i]);
            std::string line;
            while (std::getline(in, line)) {
                size_t sep = line.find('|');
                if (sep != std::string::npos) {
                    out[i][line.substr(0, sep)] = unescape(line.substr(sep + 1));
                }
            }
        }
        return out;
    }();
    return all;
}

int clampLang(int lang) {
    return (lang < 0 || lang >= static_cast<int>(CODES.size())) ? 0 : lang;
}

std::string overrideKey(int lang, const std::string& key) {
    return lang == 0 ? key : key + "@" + CODES[lang];
}

// file format: key|text  (newlines are saved as backslash-n)
std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\') {
            out += "\\\\";
        } else if (c == '\n') {
            out += "\\n";
        } else if (c != '\r') {
            out += c;
        }
    }
    return out;
}

std::string unescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            ++i;
            out += (s[i] == 'n') ? '\n' : s[i];
        } else {
            out += s[i];
        }
    }
    return out;
}

void saveLocked() {
    std::error_code ec;
    std::filesystem::create_directories("data", ec);
    std::ofstream out("data/messages.txt");
    for (const auto& e : overrides) {
        out << e.first << "|" << escape(e.second) << "\n";
    }
}

}  // namespace

namespace Msg {

int languageCount() { return static_cast<int>(CODES.size()); }
std::string languageName(int lang) { return NAMES[clampLang(lang)]; }

int languageFromCode(const std::string& code) {
    for (size_t i = 0; i < CODES.size(); ++i) {
        if (code.rfind(CODES[i], 0) == 0) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

void load() {
    std::lock_guard<std::mutex> lock(mtx);
    overrides.clear();
    std::ifstream in("data/messages.txt");
    std::string line;
    while (std::getline(in, line)) {
        size_t sep = line.find('|');
        if (sep == std::string::npos) {
            continue;
        }
        std::string key = line.substr(0, sep);
        if (exists(key.substr(0, key.find('@')))) {
            overrides[key] = unescape(line.substr(sep + 1));
        }
    }
}

std::string get(int lang, const std::string& key) {
    lang = clampLang(lang);
    std::lock_guard<std::mutex> lock(mtx);
    auto it = overrides.find(overrideKey(lang, key));
    if (it != overrides.end()) {
        return it->second;
    }
    auto d = tables()[lang].find(key);
    return d != tables()[lang].end() ? d->second : "[missing text: " + key + "]";
}

std::string fmt(int lang, const std::string& key, const std::map<std::string, std::string>& vars) {
    const std::string text = get(lang, key);
    std::string out;
    // single pass, so a player name containing {word} is never expanded again
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '{') {
            size_t end = text.find('}', i);
            if (end != std::string::npos) {
                auto v = vars.find(text.substr(i + 1, end - i - 1));
                if (v != vars.end()) {
                    out += v->second;
                    i = end + 1;
                    continue;
                }
            }
        }
        out += text[i++];
    }
    return out;
}

bool exists(const std::string& key) {
    return tables()[0].count(key) > 0;
}

std::string placeholders(const std::string& key) {
    auto d = tables()[0].find(key);
    if (d == tables()[0].end()) {
        return "";
    }
    std::string out;
    const std::string& t = d->second;
    for (size_t a = t.find('{'); a != std::string::npos; a = t.find('{', a + 1)) {
        size_t b = t.find('}', a);
        if (b == std::string::npos) {
            break;
        }
        std::string token = t.substr(a, b - a + 1);
        if (out.find(token) == std::string::npos) {
            out += (out.empty() ? "" : " ") + token;
        }
    }
    return out;
}

bool isCustom(int lang, const std::string& key) {
    std::lock_guard<std::mutex> lock(mtx);
    return overrides.count(overrideKey(clampLang(lang), key)) > 0;
}

bool set(int lang, const std::string& key, const std::string& text) {
    if (!exists(key)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mtx);
    overrides[overrideKey(clampLang(lang), key)] = text;
    saveLocked();
    return true;
}

bool reset(int lang, const std::string& key) {
    if (!exists(key)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mtx);
    overrides.erase(overrideKey(clampLang(lang), key));
    saveLocked();
    return true;
}

// the texts the owner can edit
std::vector<std::string> keys() {
    std::vector<std::string> out;
    for (const auto& m : metas()) {
        out.push_back(m.key);
    }
    return out;
}

std::vector<std::string> categoryNames() {
    return {"🎮 Lobby & start", "🕵️ Role DMs", "🎤 Clue rounds", "💬 Discussion & poll",
            "🗳️ Voting & results", "🏁 Game over & money", "👋 Welcome & help"};
}

std::vector<std::string> keysInCategory(int category) {
    std::vector<std::string> out;
    for (const auto& m : metas()) {
        if (m.category == category) {
            out.push_back(m.key);
        }
    }
    return out;
}

std::string label(const std::string& key) {
    for (const auto& m : metas()) {
        if (key == m.key) {
            return m.label;
        }
    }
    return key;
}

std::vector<std::string> splitBar(const std::string& text) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : text) {
        if (c == '|') {
            if (!cur.empty()) {
                parts.push_back(cur);
            }
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) {
        parts.push_back(cur);
    }
    return parts;
}

}  // namespace Msg
