FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    git \
    ca-certificates \
    libboost-system-dev \
    libcurl4-openssl-dev \
    libssl-dev \
    zlib1g-dev nlohmann-json3-dev \
    && rm -rf /var/lib/apt/lists/*

RUN git clone --depth 1 https://github.com/reo7sp/tgbot-cpp.git /tmp/tgbot-cpp \
    && cmake -S /tmp/tgbot-cpp -B /tmp/tgbot-cpp/build \
    && cmake --build /tmp/tgbot-cpp/build -j"$(nproc)" \
    && cmake --install /tmp/tgbot-cpp/build \
    && ldconfig \
    && rm -rf /tmp/tgbot-cpp

WORKDIR /app
COPY . .

RUN g++ -std=c++20 -O2 src/main_telegram.cpp src/GameEngine.cpp src/BotStore.cpp src/Messages.cpp src/Extras.cpp src/Arena.cpp src/Referee.cpp \
    -o imposter_bot -lTgBot -lcurl -lssl -lcrypto -lpthread \
    && mkdir -p data words

CMD ["./imposter_bot"]
