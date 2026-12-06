# Imposterism & Shaxsiyat (Team AG)

Final group project for **Computer Programming (4-CPR-10-386)**, Central Asian University, Fall 2026-2027.

- **Team:** AG (solo) - Xushnudbek Yakubov Faxriddin o'g'li, Student ID 260290
- **Language:** C++ (Imposterism: C++20)

- **Repositories:** Imposterism: https://github.com/ag-lider/imposterism-botv2 | Shaxsiyat: https://github.com/ag-lider/Shaxsiyat

## What the programs do

### Imposterism - Telegram hidden-role word game bot
A bot that hosts the game so no person has to. Players join a lobby in a Telegram group, get secret roles and words privately, give clues, vote, and the bot announces the winner and updates a leaderboard. Includes buttons, timers, a shop with wallets, and admin tools.

### Shaxsiyat - Uzbek personality test (Qt desktop app)
A 100-question, MBTI-inspired test (7 answer choices per question, 20 pages) that gives a four-letter type with a description in Uzbek, plus a guide to all 16 types. Self-reflection tool, not a diagnosis.

## Project structure (Imposterism)

| File / folder | Job |
|---|---|
| `src/main_telegram.cpp` | Commands, buttons, timers, messages |
| `src/GameEngine.*` (class) | Roles, turns, voting, winner |
| `src/BotStore.*` (class) | Wallets, prices, admin, groups |
| `src/Messages.*` (namespace) | Editable bot texts |
| `tests/test_console.cpp` | Unit tests and console game, no Telegram needed |
| `run.sh`, `DEPLOY.md` | One-command build/run; Docker deployment guide |
| `words/`, `data/` | Input word pairs; saved wallets and leaderboard |

## C++ concepts used
Classes and structs, vectors and maps, enums, file handling, pointers and lambdas, threads and mutex, functions, loops, strings, arrays, Qt signals and slots.

## How to compile and run

### Imposterism
Requirements: Ubuntu/WSL, g++ (C++20), libcurl, OpenSSL, [tgbot-cpp](https://github.com/reo7sp/tgbot-cpp), and a bot token from BotFather.

```bash
git clone https://github.com/ag-lider/imposterism-botv2.git
cd imposterism-botv2
echo "BOT_TOKEN=your-token" > .env   # never commit the token
bash run.sh
```

`run.sh` rebuilds and starts the bot only if the build succeeds. For 24/7 hosting with Docker: `docker compose up -d --build` (see `DEPLOY.md`).

Run the unit tests (no Telegram needed):

```bash
g++ -std=c++20 -Isrc tests/test_console.cpp src/GameEngine.cpp src/BotStore.cpp src/Messages.cpp -o test && ./test
```

### Shaxsiyat
Requirements: Qt and a C++ compiler. Open the project in Qt Creator, build, and run.

## Sample use
- **Imposterism:** add the bot to a group, send the start command, join with the button, follow the buttons. Each player presses START in a private chat with the bot once. Invalid input example: `/extra abc` -> the bot replies with an error and keeps running.
- **Shaxsiyat:** Start test -> read rules -> answer questions (use the question map to jump) -> read result -> Share or Retake.

## Screenshots
Add screenshots here, for example: `docs/imposterism_lobby.png`, `docs/shaxsiyat_result.png`.

## Testing
See the test table in the report (`AG_Report.pdf`). `test_console.cpp` runs the game logic without Telegram.

## AI acknowledgement
AI tools, including Claude, wrote most of the code from the author's prompts. The author tested, fixed and deployed it and can explain every part. AI-generated code is acknowledged in source comments.

## Author
Xushnudbek Yakubov Faxriddin o'g'li (260290)
