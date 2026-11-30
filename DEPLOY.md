# Running the bot

## On your PC (Ubuntu / WSL terminal) - the easy way

1. Create a file named `.env` in this folder with ONE line (use the NEW token from @BotFather):
   ```
   BOT_TOKEN=123456:ABC-your-token
   ```
2. Run:
   ```
   bash run.sh
   ```
   It stops any old copy, rebuilds, and only starts the bot if the build succeeded.
   You should see `BUILD OK` and `IMPOSTERISM bot VERSION v6 ...`.
3. Check in Telegram: send `/version` to the bot. It must say `v6`.

Only ONE copy of the bot may run per token (PC or server, not both).

## 24/7 on a Linux server (Docker)

```bash
curl -fsSL https://get.docker.com | sh
git clone https://github.com/ag-lider/imposterism-bot.git
cd imposterism-bot
echo "BOT_TOKEN=put-your-token-here" > .env
docker compose up -d --build
```

- Logs: `docker compose logs -f`
- Update after a push: `git pull && docker compose up -d --build`
- Stop: `docker compose down`

Wallets, leaderboard, prices, stickers and your edited messages live in `./data`.
