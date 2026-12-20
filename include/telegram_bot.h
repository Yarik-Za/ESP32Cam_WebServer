
#pragma once

#include <Arduino.h>

class TelegramBotManager
{
public:
    void begin();
    void loop();

    bool sendMessage(const String &message);
    bool isReady() const;

private:
    bool _initialized = false;
    uint32_t _lastPollTime = 0;
    int32_t _lastUpdateId = 0;

    void pollUpdates();
    void handleCommand(const String &chatId, const String &command);
    bool sendMessageTo(const String &chatId, const String &message);
};

extern TelegramBotManager telegramBot;
