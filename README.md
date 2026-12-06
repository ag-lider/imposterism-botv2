# Imposterism - Telegram word game bot

Final group project (Team AG) for **Computer Programming (4-CPR-10-386)**, Central Asian University, Fall 2026-2027.

- **Author:** Xushnudbek Yakubov Faxriddin o'g'li (Student ID 260290), solo developer
- **Language:** C++20 with tgbot-cpp and libcurl
- **Other project of the team:** [Shaxsiyat](https://github.com/ag-lider/Shaxsiyat) (Uzbek personality test)

## What the program does
Imposterism is a hidden-role word game that a Telegram bot hosts, so no person has to be the host.

1. Players join a lobby in a Telegram group.
2. The bot sends each player a secret role and word in a private message.
3. Players give clues one at a time, then discuss freely.
4. The group votes, or asks for more clues, and one player is removed.
5. If the removed player is Mr. White, he gets one guess at the secret word.
6. The bot announces the winner and updates the leaderboard.

Citizens win when no impostor is left. Impostors win when they are at least as many as the citizens.
The bot also has buttons, timers, a shop with wallets, and admin tools.

## Project structure

| Path | Job |
|---|---|
| `src/main_telegram.cpp` | Commands, buttons, timers, messages |
| `src/GameEngine.*` | Class: roles, turns, voting, winner |
| `src/BotStore.*` | Class: wallets, prices, admin, groups |
| `src/Messages.*` | Namespace: editable bot texts |
| `tests/test_console.cpp` | Unit tests and console game, no Telegram needed |
| `words/` | Word pairs in 9 categories |
| `Dockerfile` | Container build for 24/7 hosting |
| `run.sh` | One-command build and run |
| `DEPLOY.md` | Deployment guide |

## C++ concepts used
Classes and structs, vectors and maps, enums, file handling, pointers and lambdas, threads and mutex, strings, functions, loops, random numbers (`mt19937`).

## How to compile and run

Requirements: Ubuntu or WSL, g++ (C++20), libcurl, OpenSSL, [tgbot-cpp](https://github.com/reo7sp/tgbot-cpp), and a bot token from [@BotFather](https://t.me/BotFather).

```bash
git clone https://github.com/ag-lider/imposterism-botv2.git
cd imposterism-botv2
echo "BOT_TOKEN=your-token" > .env     # never commit this file
bash run.sh
```

`run.sh` stops any old copy, rebuilds, and starts the bot only if the build succeeded. In Telegram, send `/version` to check that the bot is running.

With Docker:

```bash
docker build -t imposterism-bot .
docker run -d -e BOT_TOKEN=your-token imposterism-bot
```

The bot is deployed 24/7 on Railway from this repository. See `DEPLOY.md` for details.

### Run the tests (no Telegram needed)
```bash
g++ -std=c++20 -Isrc tests/test_console.cpp src/GameEngine.cpp src/BotStore.cpp src/Messages.cpp -o test
./test
```

## Sample use
1. Add the bot to a Telegram group and send the start command.
2. Players press the join button. Each player presses START once in a private chat with the bot.
3. Follow the buttons through clues, discussion and voting.
4. Invalid input example: `/extra abc` -> the bot replies with an error message and keeps running.

## Screenshots
Add images to a `docs/` folder and link them here:

```
![Lobby](docs/lobby.png)
![Voting](docs/voting.png)
```

## Testing
The test table is in the project report (`AG_Report.pdf`). The unit tests are in `tests/test_console.cpp`.

## AI acknowledgement
AI tools, including Claude, wrote most of the code from the author's prompts. The author tested, fixed and deployed it, and can explain every part. AI-generated code is acknowledged in the source comments.
