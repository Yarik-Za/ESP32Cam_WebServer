#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>

#include "telegram_bot.h"
#include "camera_manager.h"
#include "wifi_manager.h"
#include "config.h"
#include "secrets_loader.h"
#include "telegram_ca.h"
#include "reset_reason.h"

TelegramBotManager telegramBot;

namespace
{
    constexpr size_t COMMAND_SIZE = 32;
    constexpr size_t MESSAGE_SIZE = 384;
    constexpr uint8_t SEND_ATTEMPTS = 5;
    constexpr uint16_t HTTP_TIMEOUT_MS = 5000;
    constexpr uint32_t TASK_STACK_BYTES = 12288;

    String telegramApiUrl(const String &method)
    {
        return "https://api.telegram.org/bot" +
               String(Secrets::TELEGRAM_BOT_TOKEN) + "/" + method;
    }

    String urlEncode(const String &value)
    {
        const char hex[] = "0123456789ABCDEF";
        String encoded;

        for (size_t i = 0; i < value.length(); i++)
        {
            uint8_t c = static_cast<uint8_t>(value[i]);

            if ((c >= 'a' && c <= 'z') ||
                (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') ||
                c == '-' || c == '_' || c == '.' || c == '~')
            {
                encoded += static_cast<char>(c);
            }
            else
            {
                encoded += '%';
                encoded += hex[c >> 4];
                encoded += hex[c & 0x0F];
            }
        }

        return encoded;
    }

    String extractJsonString(
        const String &json,
        const String &key,
        size_t start = 0)
    {
        String search = "\"" + key + "\":\"";
        int keyPosition = json.indexOf(search, start);

        if (keyPosition < 0)
        {
            return "";
        }

        size_t position = keyPosition + search.length();
        String result;
        bool escaped = false;

        while (position < json.length())
        {
            char c = json[position++];

            if (escaped)
            {
                switch (c)
                {
                case 'n':
                    result += '\n';
                    break;
                case 'r':
                    result += '\r';
                    break;
                case 't':
                    result += '\t';
                    break;
                default:
                    result += c;
                    break;
                }

                escaped = false;
                continue;
            }

            if (c == '\\')
            {
                escaped = true;
                continue;
            }

            if (c == '"')
            {
                break;
            }

            result += c;
        }

        return result;
    }

    String extractJsonNumber(
        const String &json,
        const String &key,
        size_t start = 0)
    {
        String search = "\"" + key + "\":";
        int position = json.indexOf(search, start);

        if (position < 0)
        {
            return "";
        }

        position += search.length();

        while (position < json.length() &&
               json[position] == ' ')
        {
            position++;
        }

        String result;

        while (position < json.length())
        {
            char c = json[position];

            if ((c >= '0' && c <= '9') || c == '-')
            {
                result += c;
                position++;
            }
            else
            {
                break;
            }
        }

        return result;
    }

}

void TelegramBotManager::begin()
{
    Serial.println("[TELEGRAM] Initializing...");

    if (String(Secrets::TELEGRAM_BOT_TOKEN).isEmpty() ||
        String(Secrets::TELEGRAM_CHAT_ID).isEmpty())
    {
        Serial.println("[TELEGRAM] Token or Chat ID not configured.");
        return;
    }

    _commands = xQueueCreate(4, COMMAND_SIZE);
    _outbox = xQueueCreate(4, MESSAGE_SIZE);

    if (_commands == nullptr || _outbox == nullptr)
    {
        Serial.println("[TELEGRAM] Not enough memory for queues.");
        return;
    }

    // Время нужно для проверки сертификата.
    configTime(0, 0, "pool.ntp.org", "time.google.com");

    if (xTaskCreatePinnedToCore(
            taskEntry, "telegram", TASK_STACK_BYTES, this, 1, nullptr, 0) != pdPASS)
    {
        Serial.println("[TELEGRAM] Failed to start network task.");
        return;
    }

    _initialized = true;
    Serial.println("[TELEGRAM] Bot initialized.");
}

bool TelegramBotManager::isReady() const
{
    return _initialized;
}

void TelegramBotManager::loop()
{
    if (!_initialized)
    {
        return;
    }

    char command[COMMAND_SIZE];

    if (xQueueReceive(_commands, command, 0) == pdTRUE)
    {
        handleCommand(String(command));
    }
}

bool TelegramBotManager::sendMessage(const String &message)
{
    if (!_initialized)
    {
        return false;
    }

    char item[MESSAGE_SIZE];
    strlcpy(item, message.c_str(), sizeof(item));
    return xQueueSend(_outbox, item, 0) == pdTRUE;
}

void TelegramBotManager::taskEntry(void *self)
{
    static_cast<TelegramBotManager *>(self)->networkTask();
}

void TelegramBotManager::networkTask()
{
    static char pending[MESSAGE_SIZE];
    uint8_t attemptsLeft = 0;

    for (;;)
    {
        uint32_t waitMs = TELEGRAM_POLL_INTERVAL_MS;

        if (WiFi.status() == WL_CONNECTED)
        {
            if (attemptsLeft == 0 &&
                xQueueReceive(_outbox, pending, 0) == pdTRUE)
            {
                attemptsLeft = SEND_ATTEMPTS;
            }

            bool ok = true;

            if (attemptsLeft > 0)
            {
                ok = deliver(pending);
                attemptsLeft = ok ? 0 : attemptsLeft - 1;
            }

            ok = pollUpdates() && ok;

            if (!ok)
            {
                waitMs = TELEGRAM_RECONNECT_INTERVAL_MS;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(waitMs));
    }
}

bool TelegramBotManager::deliver(const char *text)
{
    WiFiClientSecure client;
    client.setCACert(TELEGRAM_ROOT_CA);

    HTTPClient http;
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);

    if (!http.begin(client, telegramApiUrl("sendMessage")))
    {
        Serial.println("[TELEGRAM] HTTP connection failed.");
        return false;
    }

    http.addHeader("Content-Type", "application/x-www-form-urlencoded");

    String body = "chat_id=" + urlEncode(String(Secrets::TELEGRAM_CHAT_ID));
    body += "&text=" + urlEncode(String(text));

    const int responseCode = http.POST(body);
    http.end();

    if (responseCode != HTTP_CODE_OK)
    {
        Serial.printf("[TELEGRAM] Send failed. HTTP: %d\n", responseCode);
        return false;
    }

    Serial.println("[TELEGRAM] Message sent.");
    return true;
}

bool TelegramBotManager::pollUpdates()
{
    WiFiClientSecure client;
    client.setCACert(TELEGRAM_ROOT_CA);

    HTTPClient http;
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);

    // Первый запрос после загрузки берёт только последнее обновление и
    // не выполняет его: старые команды не должны срабатывать.
    String url = telegramApiUrl("getUpdates");
    url += "?timeout=0&offset=";
    url += _backlogSkipped ? String(_nextUpdateId) : String("-1");

    if (!http.begin(client, url))
    {
        Serial.println("[TELEGRAM] Poll connection failed.");
        return false;
    }

    const int responseCode = http.GET();

    if (responseCode != HTTP_CODE_OK)
    {
        Serial.printf(
            "[TELEGRAM] Poll failed. HTTP: %d\n",
            responseCode);

        Serial.printf(
            "[TELEGRAM] Error: %s\n",
            http.errorToString(responseCode).c_str());

        Serial.printf(
            "[TELEGRAM] Wi-Fi RSSI: %d dBm\n",
            WiFi.RSSI());

        Serial.printf(
            "[TELEGRAM] Free heap: %lu bytes\n",
            (unsigned long)ESP.getFreeHeap());

        http.end();
        return false;
    }
    
    const String response = http.getString();
    http.end();

    const bool execute = _backlogSkipped;
    _backlogSkipped = true;

    int updatePosition = response.indexOf("\"update_id\":");

    while (updatePosition >= 0)
    {
        const int nextUpdate =
            response.indexOf("\"update_id\":", updatePosition + 12);
        const String update = response.substring(
            updatePosition,
            nextUpdate >= 0 ? nextUpdate : static_cast<int>(response.length()));

        const String idText = extractJsonNumber(update, "update_id");

        if (idText.isEmpty())
        {
            break;
        }

        const int32_t updateId = idText.toInt();

        if (updateId >= _nextUpdateId)
        {
            _nextUpdateId = updateId + 1;
        }

        const int chatPosition = update.indexOf("\"chat\":{");
        String chatId;

        if (chatPosition >= 0)
        {
            chatId = extractJsonNumber(update, "id", chatPosition);
        }

        String text = extractJsonString(update, "text");

        // "/status@имя_бота" в группах равно "/status".
        const int at = text.indexOf('@');

        if (at > 0)
        {
            text = text.substring(0, at);
        }

        if (execute && chatId == String(Secrets::TELEGRAM_CHAT_ID) &&
            !text.isEmpty() && text.length() < COMMAND_SIZE)
        {
            char command[COMMAND_SIZE];
            strlcpy(command, text.c_str(), sizeof(command));
            xQueueSend(_commands, command, 0);
        }

        updatePosition = nextUpdate;
    }

    return true;
}

void TelegramBotManager::handleCommand(const String &command)
{
    Serial.printf("[TELEGRAM] Command received: %s\n", command.c_str());

    if (command == "/start" || command == "/help")
    {
        sendMessage(
            "ESP32-CAM is online!\n\n"
            "/status - Camera status\n"
            "/stream_on - Start stream\n"
            "/stream_off - Stop stream");
    }
    else if (command == "/status")
    {
        String status = "ESP32-CAM status\n\n";
        status += "IP: " + wifiManager.getIP() + "\n";
        status += "Camera: ";
        status += cameraManager.isReady() ? "Ready\n" : "Not ready\n";
        status += "Stream: ";
        status += cameraManager.isStreaming() ? "Running\n" : "Stopped\n";
        status += "Flash: " + String(cameraManager.getFlash()) + "\n";
        status += "Temperature: " + String(temperatureRead(), 1) + " C\n";
        status += "Uptime: " + String(millis() / 60000) + " min\n";
        status += "Last reset: ";
        status += resetReasonName(esp_reset_reason());
        sendMessage(status);
    }
    else if (command == "/stream_on")
    {
        cameraManager.startStream();
        sendMessage(cameraManager.isStreaming()
                        ? "Camera stream enabled."
                        : "Failed to start camera stream.");
    }
    else if (command == "/stream_off")
    {
        cameraManager.stopStream();
        sendMessage("Camera stream disabled.");
    }
}
