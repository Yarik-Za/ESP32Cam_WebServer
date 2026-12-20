
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

#include "telegram_bot.h"
#include "camera_manager.h"
#include "wifi_manager.h"
#include "config.h"
#include "secrets.h"

TelegramBotManager telegramBot;

namespace
{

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
        _initialized = false;
        return;
    }

    _lastPollTime = millis();
    _initialized = true;

    Serial.println("[TELEGRAM] Bot initialized.");
}

void TelegramBotManager::loop()
{
    if (!_initialized || !wifiManager.isConnected())
    {
        return;
    }

    if (millis() - _lastPollTime < TELEGRAM_POLL_INTERVAL_MS)
    {
        return;
    }

    _lastPollTime = millis();
    pollUpdates();
}

bool TelegramBotManager::isReady() const
{
    return _initialized;
}

bool TelegramBotManager::sendMessage(const String &message)
{
    if (!_initialized)
    {
        return false;
    }

    return sendMessageTo(Secrets::TELEGRAM_CHAT_ID, message);
}

bool TelegramBotManager::sendMessageTo(
    const String &chatId,
    const String &message)
{
    if (!_initialized || !wifiManager.isConnected())
    {
        return false;
    }

    if (chatId != String(Secrets::TELEGRAM_CHAT_ID))
    {
        return false;
    }

    WiFiClientSecure client;
    client.setInsecure();

    HTTPClient http;

    if (!http.begin(client, telegramApiUrl("sendMessage")))
    {
        Serial.println("[TELEGRAM] HTTP connection failed.");
        return false;
    }

    http.addHeader(
        "Content-Type",
        "application/x-www-form-urlencoded");

    String body = "chat_id=" + urlEncode(chatId);
    body += "&text=" + urlEncode(message);

    int responseCode = http.POST(body);

    http.end();

    if (responseCode != HTTP_CODE_OK)
    {
        Serial.printf(
            "[TELEGRAM] Send failed. HTTP: %d\n",
            responseCode);
        return false;
    }

    Serial.println("[TELEGRAM] Message sent.");
    return true;
}

void TelegramBotManager::pollUpdates()
{
    WiFiClientSecure client;
    client.setInsecure();

    HTTPClient http;

    String url = telegramApiUrl("getUpdates");
    url += "?offset=" + String(_lastUpdateId);
    url += "&timeout=0";

    if (!http.begin(client, url))
    {
        Serial.println("[TELEGRAM] Poll connection failed.");
        return;
    }

    int responseCode = http.GET();

    if (responseCode != HTTP_CODE_OK)
    {
        Serial.printf(
            "[TELEGRAM] Poll failed. HTTP: %d\n",
            responseCode);

        http.end();
        return;
    }

    String response = http.getString();
    http.end();

    size_t position = 0;

    while (true)
    {
        int updatePosition = response.indexOf(
            "\"update_id\":",
            position);

        if (updatePosition < 0)
        {
            break;
        }

        String updateIdText = extractJsonNumber(
            response,
            "update_id",
            updatePosition);

        if (updateIdText.isEmpty())
        {
            break;
        }

        int32_t updateId = updateIdText.toInt();

        if (updateId >= _lastUpdateId)
        {
            _lastUpdateId = updateId + 1;
        }

        int nextUpdate = response.indexOf(
            "\"update_id\":",
            updatePosition + 12);

        size_t updateEnd = nextUpdate >= 0
                               ? static_cast<size_t>(nextUpdate)
                               : response.length();

        String update = response.substring(
            updatePosition,
            updateEnd);

        String chatId;
        int chatPosition = update.indexOf("\"chat\":{");

        if (chatPosition >= 0)
        {
            chatId = extractJsonNumber(
                update,
                "id",
                chatPosition);
        }

        String message = extractJsonString(update, "text");

        if (!chatId.isEmpty() &&
            !message.isEmpty() &&
            chatId == String(Secrets::TELEGRAM_CHAT_ID))
        {
            handleCommand(chatId, message);
        }

        position = updateEnd;
    }
}

void TelegramBotManager::handleCommand(
    const String &chatId,
    const String &command)
{
    Serial.printf(
        "[TELEGRAM] Command received: %s\n",
        command.c_str());

    if (command == "/start")
    {
        sendMessageTo(
            chatId,
            "ESP32-CAM is online!\n\n"
            "/status - Camera status\n"
            "/stream_on - Start stream\n"
            "/stream_off - Stop stream");
    }
    else if (command == "/status")
    {
        String status = "ESP32-CAM status\n\n";

        status += "Wi-Fi: ";
        status += wifiManager.isConnected() ? "Connected\n" : "Disconnected\n";

        status += "IP: ";
        status += wifiManager.getIP() + "\n";

        status += "Camera: ";
        status += cameraManager.isReady() ? "Ready\n" : "Not ready\n";

        status += "Stream: ";
        status += cameraManager.isStreaming() ? "Running\n" : "Stopped\n";

        status += "Flash: ";
        status += String(cameraManager.getFlash());

        sendMessageTo(chatId, status);
    }
    else if (command == "/stream_on")
    {
        cameraManager.startStream();
        sendMessageTo(chatId, "Camera stream enabled.");
    }
    else if (command == "/stream_off")
    {
        cameraManager.stopStream();
        sendMessageTo(chatId, "Camera stream disabled.");
    }
}
