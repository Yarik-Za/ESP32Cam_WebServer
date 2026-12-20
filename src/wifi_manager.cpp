
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <nvs_flash.h>
#include <esp_err.h>

#include "wifi_manager.h"
#include "config.h"
#include "telegram_bot.h"

WiFiManager wifiManager;

namespace
{
    bool connectionNotificationPending = false;
    uint32_t lastNotificationAttempt = 0;

    constexpr uint32_t NOTIFICATION_RETRY_MS = 10000;
}

bool WiFiManager::begin()
{
    Serial.println("[WIFI] Starting Wi-Fi manager...");

    WiFi.persistent(false);
    WiFi.setAutoReconnect(true);

    esp_err_t nvsResult = nvs_flash_init();

    if (nvsResult != ESP_OK)
    {
        Serial.printf(
            "[WIFI] NVS initialization error: %s (0x%x)\n",
            esp_err_to_name(nvsResult),
            nvsResult);

        Serial.println(
            "[WIFI] NVS was not erased. Check partition table or NVS state.");
    }

    if (!loadCredentials())
    {
        Serial.println("[WIFI] No saved credentials.");
        startConfigAP();
        return true;
    }

    if (connectToWiFi())
    {
        stopConfigAP();
        return true;
    }

    Serial.println("[WIFI] Connection failed. Starting setup AP.");
    startConfigAP();

    return true;
}

void WiFiManager::loop()
{
    if (WiFi.status() == WL_CONNECTED)
    {
        if (!_connected)
        {
            _connected = true;
            connectionNotificationPending = true;

            String ip = WiFi.localIP().toString();

            Serial.println("[WIFI] Connected successfully!");
            Serial.printf("[WIFI] Local IP: %s\n", ip.c_str());
            Serial.printf("[WIFI] Local IP: %s\n", ip.c_str());

            if (_configMode)
            {
                stopConfigAP();
            }
        }

        if (connectionNotificationPending &&
            millis() - lastNotificationAttempt >= NOTIFICATION_RETRY_MS)
        {
            lastNotificationAttempt = millis();

            String message;
            message += "ESP32-CAM ONLINE\n\n";
            message += "Wi-Fi connection successful!\n";
            message += "Network: " + WiFi.SSID() + "\n";
            message += "Local IP: " + WiFi.localIP().toString() + "\n";
            message += "Web panel: http://" + WiFi.localIP().toString() + "\n";
            message += "Camera: ready to check";

            if (telegramBot.sendMessage(message))
            {
                connectionNotificationPending = false;
                Serial.println("[WIFI] Telegram notification sent.");
            }
            else
            {
                Serial.println("[WIFI] Telegram notification failed. Will retry.");
            }
        }

        return;
    }

    if (_connected)
    {
        _connected = false;
        Serial.println("[WIFI] Connection lost.");
    }

    if (_ssid.isEmpty())
    {
        return;
    }

    if (millis() - _lastReconnectAttempt < WIFI_RECONNECT_INTERVAL_MS)
    {
        return;
    }

    _lastReconnectAttempt = millis();

    Serial.println("[WIFI] Reconnecting...");
    WiFi.begin(_ssid.c_str(), _password.c_str());
}

bool WiFiManager::loadCredentials()
{
    Preferences preferences;

    if (!preferences.begin(WIFI_NVS_NAMESPACE, true))
    {
        Serial.println(
            "[WIFI] Credentials namespace is unavailable. "
            "This can be normal on first boot.");

        return false;
    }

    _ssid = preferences.getString(WIFI_NVS_SSID_KEY, "");
    _password = preferences.getString(WIFI_NVS_PASS_KEY, "");

    preferences.end();

    if (_ssid.isEmpty())
    {
        Serial.println("[WIFI] No SSID stored in NVS.");
        return false;
    }

    Serial.println("[WIFI] Saved credentials loaded.");
    return true;
}

bool WiFiManager::saveCredentials(
    const String &ssid,
    const String &password)
{
    if (ssid.isEmpty())
    {
        Serial.println("[WIFI] SSID cannot be empty.");
        return false;
    }

    Preferences preferences;

    if (!preferences.begin(WIFI_NVS_NAMESPACE, false))
    {
        Serial.println("[WIFI] Cannot open NVS for writing.");
        return false;
    }

    size_t writtenSSID = preferences.putString(
        WIFI_NVS_SSID_KEY,
        ssid);

    size_t writtenPassword = preferences.putString(
        WIFI_NVS_PASS_KEY,
        password);

    bool ssidSaved =
        writtenSSID == ssid.length();

    bool passwordSaved =
        password.isEmpty()
            ? preferences.isKey(WIFI_NVS_PASS_KEY)
            : writtenPassword == password.length();

    preferences.end();

    if (!ssidSaved || !passwordSaved)
    {
        Serial.println("[WIFI] Failed to save credentials.");
        return false;
    }

    _ssid = ssid;
    _password = password;

    Serial.println("[WIFI] Credentials saved.");

    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(_ssid.c_str(), _password.c_str());

    uint32_t startedAt = millis();

    Serial.printf("[WIFI] Connecting to %s", _ssid.c_str());

    while (WiFi.status() != WL_CONNECTED &&
           millis() - startedAt < WIFI_CONNECT_TIMEOUT_MS)
    {
        delay(250);
        Serial.print(".");
    }

    Serial.println();

    if (WiFi.status() == WL_CONNECTED)
    {
        _connected = false;
        connectionNotificationPending = true;

        Serial.printf(
            "[WIFI] Connected. IP: %s\n",
            WiFi.localIP().toString().c_str());

        stopConfigAP();
        return true;
    }

    _connected = false;

    Serial.println(
        "[WIFI] Connection failed. Setup AP remains active.");

    startConfigAP();
    return false;
}

bool WiFiManager::clearCredentials()
{
    Preferences preferences;

    if (!preferences.begin(WIFI_NVS_NAMESPACE, false))
    {
        Serial.println("[WIFI] Cannot open NVS to clear credentials.");
        return false;
    }

    bool result = preferences.clear();
    preferences.end();

    if (result)
    {
        _ssid = "";
        _password = "";
        _connected = false;
        connectionNotificationPending = false;

        WiFi.disconnect(true, true);
        startConfigAP();

        Serial.println("[WIFI] Saved credentials cleared.");
    }

    return result;
}

bool WiFiManager::connectToWiFi()
{
    if (_ssid.isEmpty())
    {
        return false;
    }

    WiFi.mode(WIFI_STA);
    WiFi.begin(_ssid.c_str(), _password.c_str());

    uint32_t startedAt = millis();

    Serial.printf("[WIFI] Connecting to %s", _ssid.c_str());

    while (WiFi.status() != WL_CONNECTED &&
           millis() - startedAt < WIFI_CONNECT_TIMEOUT_MS)
    {
        delay(250);
        Serial.print(".");
    }

    Serial.println();

    if (WiFi.status() == WL_CONNECTED)
    {
        _connected = false;
        connectionNotificationPending = true;

        Serial.printf(
            "[WIFI] Connected. IP: %s\n",
            WiFi.localIP().toString().c_str());

        return true;
    }

    _connected = false;
    return false;
}

void WiFiManager::startConfigAP()
{
    WiFi.mode(WIFI_AP_STA);

    WiFi.softAPConfig(
        WIFI_AP_IP,
        WIFI_AP_GATEWAY,
        WIFI_AP_SUBNET);

    bool result = WiFi.softAP(
        WIFI_AP_SSID,
        WIFI_AP_PASSWORD,
        WIFI_AP_CHANNEL,
        false,
        WIFI_AP_MAX_CLIENTS);

    _configMode = result;

    if (result)
    {
        Serial.println("[WIFI] Setup AP started.");
        Serial.printf("[WIFI] SSID: %s\n", WIFI_AP_SSID);

        Serial.printf(
            "[WIFI] IP: %s\n",
            WiFi.softAPIP().toString().c_str());
    }
    else
    {
        Serial.println("[WIFI] Failed to start setup AP.");
    }
}

void WiFiManager::stopConfigAP()
{
    if (!_configMode)
    {
        return;
    }

    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);

    _configMode = false;

    Serial.println("[WIFI] Setup AP disabled.");
}

bool WiFiManager::isConnected() const
{
    return WiFi.status() == WL_CONNECTED;
}

bool WiFiManager::isConfigMode() const
{
    return _configMode;
}

String WiFiManager::getIP() const
{
    if (WiFi.status() == WL_CONNECTED)
    {
        return WiFi.localIP().toString();
    }

    if (_configMode)
    {
        return WiFi.softAPIP().toString();
    }

    return "";
}

String WiFiManager::getSSID() const
{
    if (WiFi.status() == WL_CONNECTED)
    {
        return WiFi.SSID();
    }

    return _ssid;
}
