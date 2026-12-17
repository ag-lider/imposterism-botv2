#!/bin/bash
# One command: stop the old bot, rebuild, and start the NEW one.
# Usage (in the Ubuntu/WSL terminal, inside the project folder):   bash run.sh
cd "$(dirname "$0")" || exit 1

# token comes from the .env file (one line:  BOT_TOKEN=123456:ABC...)
if [ -f .env ]; then
  set -a; . ./.env; set +a
fi
BOT_TOKEN="$(printf '%s' "$BOT_TOKEN" | tr -d '\r\n "')"
if [ -z "$BOT_TOKEN" ]; then
  echo "❌ No token. Create a file named .env next to this script with one line:"
  echo "   BOT_TOKEN=your-token-from-BotFather"
  exit 1
fi
export BOT_TOKEN

echo "⏹  Stopping any old copy of the bot..."
pkill -x imposter_bot 2>/dev/null
sleep 1

echo "🔨 Building..."
rm -f imposter_bot
if ! g++ -std=c++20 -O2 src/main_telegram.cpp src/GameEngine.cpp src/BotStore.cpp src/Messages.cpp src/Extras.cpp src/Arena.cpp src/Referee.cpp \
     -o imposter_bot -lTgBot -lcurl -lssl -lcrypto -lpthread; then
  echo ""
  echo "❌ BUILD FAILED - the bot was NOT started. Copy the errors above and send them to Claude."
  exit 1
fi

echo "✅ BUILD OK - starting the bot (Ctrl+C to stop)"
mkdir -p data words
exec ./imposter_bot
