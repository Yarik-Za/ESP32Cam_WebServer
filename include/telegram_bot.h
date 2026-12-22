#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

// Сеть (HTTPS) работает в отдельной задаче и не тормозит видеопоток.
// Команды выполняются только в главном цикле: камера и Wi-Fi
// не должны вызываться из двух задач сразу. Связь - через очереди.
class TelegramBotManager
{
public:
    void begin();
    void loop();

    // Ставит сообщение в очередь на отправку.
    bool sendMessage(const String &message);
    bool isReady() const;

private:
    bool _initialized = false;
    QueueHandle_t _commands = nullptr;
    QueueHandle_t _outbox = nullptr;

    // Используются только сетевой задачей.
    int32_t _nextUpdateId = 0;
    bool _backlogSkipped = false;

    static void taskEntry(void *self);
    void networkTask();
    bool pollUpdates();
    bool deliver(const char *text);
    void handleCommand(const String &command);
};

extern TelegramBotManager telegramBot;
