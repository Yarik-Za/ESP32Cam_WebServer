#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>

#include "wifi_manager.h"
#include "config.h"
#include "secrets.h"
#include "telegram_bot.h"

WiFiManager wifiManager;

namespace
{
    bool connectionNotificationPending = false;
    uint32_t lastNotificationAttempt = 0;
    bool mdnsStarted = false;
    uint32_t lastMdnsAttempt = 0;

    constexpr uint32_t NOTIFICATION_RETRY_MS = 10000;
    constexpr uint32_t MDNS_RETRY_INTERVAL_MS = 10000;
    constexpr char HOSTNAME_NVS_NAMESPACE[] = "device_cfg";
    constexpr char HOSTNAME_NVS_KEY[] = "hostname";

    String currentHostname = DEVICE_HOSTNAME;

    bool isValidHostname(const String &hostname)
    {
        if (hostname.isEmpty() || hostname.length() > 63 ||
            hostname.startsWith("-") || hostname.endsWith("-"))
        {
            return false;
        }

        for (size_t i = 0; i < hostname.length(); ++i)
        {
            const char c = hostname[i];

            const bool valid =
                (c >= 'a' && c <= 'z') ||
                (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') ||
                c == '-';

            if (!valid)
            {
                return false;
            }
        }

        return true;
    }

    void loadHostname()
    {
        Preferences preferences;

        if (!preferences.begin(HOSTNAME_NVS_NAMESPACE, true))
        {
            Serial.println("[MDNS] Cannot open hostname preferences.");
            return;
        }

        const String saved =
            preferences.getString(HOSTNAME_NVS_KEY, DEVICE_HOSTNAME);

        preferences.end();

        if (isValidHostname(saved))
        {
            currentHostname = saved;
        }
        else
        {
            currentHostname = DEVICE_HOSTNAME;
            Serial.println("[MDNS] Invalid hostname. Using default.");
        }

        Serial.printf(
            "[MDNS] Device hostname: %s\n",
            currentHostname.c_str());
    }
}

bool WiFiManager::begin()
{
    Serial.println("[WIFI] Starting Wi-Fi manager...");

    WiFi.persistent(false);
    WiFi.setAutoReconnect(true);
    loadHostname();

    if (!loadCredentials()) {
        Serial.println("[WIFI] No saved credentials.");
        startConfigAP();
        return true;
    }

    if (connectToWiFi()) {
        return true;
    }

    Serial.println("[WIFI] Connection failed. Starting setup AP.");
    startConfigAP();
    return true;
}

void WiFiManager::loop()
{
    if (WiFi.status() == WL_CONNECTED) {
        if (!_connected) {
            _connected = true;
            connectionNotificationPending = true;

            const String ip = WiFi.localIP().toString();

            Serial.println("[WIFI] Connected successfully!");
            Serial.printf("[WIFI] Local IP: %s\n", ip.c_str());
            Serial.printf("[WIFI] Local IP: %s\n", ip.c_str());

            if (_configMode) {
                stopConfigAP();
            }
        }

        // Запускаем mDNS после подключения к Wi-Fi.
        // При ошибке повторяем попытку раз в 10 секунд.
        if (!mdnsStarted &&
            (lastMdnsAttempt == 0 ||
             millis() - lastMdnsAttempt >= MDNS_RETRY_INTERVAL_MS)) {
            lastMdnsAttempt = millis();

            if (MDNS.begin(currentHostname.c_str()))
            {
                mdnsStarted = true;
                MDNS.addService("http", "tcp", WEB_SERVER_PORT);
                Serial.printf(
                    "[WIFI] mDNS ready: http://%s.local\n",
                    currentHostname.c_str());
            }
            else
            {
                Serial.println("[WIFI] mDNS startup failed. Will retry.");
            }
        }

        // Не повторяем бесполезные попытки, если Telegram не настроен.
        if (connectionNotificationPending && !telegramBot.isReady()) {
            connectionNotificationPending = false;
        }

        if (connectionNotificationPending &&
            millis() - lastNotificationAttempt >= NOTIFICATION_RETRY_MS) {
            lastNotificationAttempt = millis();

            const String ip = WiFi.localIP().toString();

            String message;
            message += "📷 ESP32-CAM ONLINE 🟢\n\n";
            message += "📶 Wi-Fi connection successful! ✅\n";
            message += "🌐 Network: " + WiFi.SSID() + "\n";
            message += "📍 Local IP: " + ip + "\n";
            message += "🔗 Web panel: http://" + ip + "\n";
            message += "🏠 mDNS: http://" + currentHostname + ".local";

            if (telegramBot.sendMessage(message)) {
                connectionNotificationPending = false;
                Serial.println("[WIFI] Telegram notification sent.");
            } else {
                Serial.println("[WIFI] Telegram notification failed. Will retry.");
            }
        }

        return;
    }

    if (_connected) {
        _connected = false;
        Serial.println("[WIFI] Connection lost.");
    }

    if (mdnsStarted) {
        MDNS.end();
        mdnsStarted = false;
        Serial.println("[WIFI] mDNS stopped.");
    }
    lastMdnsAttempt = 0;

    if (_ssid.isEmpty()) {
        return;
    }

    if (millis() - _lastReconnectAttempt < WIFI_RECONNECT_INTERVAL_MS) {
        return;
    }

    _lastReconnectAttempt = millis();

    Serial.println("[WIFI] Reconnecting...");
    WiFi.begin(_ssid.c_str(), _password.c_str());
}

bool WiFiManager::loadCredentials()
{
    Preferences preferences;

    if (!preferences.begin(WIFI_NVS_NAMESPACE, true)) {
        Serial.println(
            "[WIFI] Credentials namespace is unavailable. "
            "This can be normal on first boot.");
        return false;
    }

    _ssid = preferences.getString(WIFI_NVS_SSID_KEY, "");
    _password = preferences.getString(WIFI_NVS_PASS_KEY, "");

    preferences.end();

    if (_ssid.isEmpty()) {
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
    if (ssid.isEmpty()) {
        Serial.println("[WIFI] SSID cannot be empty.");
        return false;
    }

    Serial.printf("[WIFI] Testing connection to %s", ssid.c_str());

    WiFi.mode(WIFI_AP_STA);
    WiFi.disconnect(false, false);
    delay(100);

    WiFi.begin(ssid.c_str(), password.c_str());

    const uint32_t startedAt = millis();

    while (WiFi.status() != WL_CONNECTED &&
           millis() - startedAt < WIFI_CONNECT_TIMEOUT_MS) {
        delay(250);
        Serial.print(".");
    }

    Serial.println();

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[WIFI] Connection failed. Credentials were not saved.");

        // Disconnect only the station interface. Do not restart the setup AP:
        // restarting it here could drop the browser before its HTTP error arrives.
        WiFi.disconnect(false, false);
        return false;
    }

    Serial.printf(
        "[WIFI] Connected. IP: %s\n",
        WiFi.localIP().toString().c_str());

    Preferences preferences;

    if (!preferences.begin(WIFI_NVS_NAMESPACE, false)) {
        Serial.println("[WIFI] Cannot open NVS for writing.");
        WiFi.disconnect(false, false);
        return false;
    }

    // Keep a copy so a partial NVS write cannot leave a mixed SSID/password pair.
    const bool hadOldSSID = preferences.isKey(WIFI_NVS_SSID_KEY);
    const bool hadOldPassword = preferences.isKey(WIFI_NVS_PASS_KEY);
    const String oldSSID = preferences.getString(WIFI_NVS_SSID_KEY, "");
    const String oldPassword = preferences.getString(WIFI_NVS_PASS_KEY, "");

    const size_t writtenSSID = preferences.putString(WIFI_NVS_SSID_KEY, ssid);
    const size_t writtenPassword = preferences.putString(WIFI_NVS_PASS_KEY, password);

    const bool ssidSaved = writtenSSID == ssid.length();
    const bool passwordSaved = password.isEmpty()
                                   ? preferences.isKey(WIFI_NVS_PASS_KEY)
                                   : writtenPassword == password.length();

    if (!ssidSaved || !passwordSaved) {
        Serial.println("[WIFI] Failed to save credentials. Restoring previous values.");

        bool rollbackOK = true;

        if (hadOldSSID) {
            rollbackOK = preferences.putString(WIFI_NVS_SSID_KEY, oldSSID) ==
                         oldSSID.length() && rollbackOK;
        } else {
            rollbackOK = (preferences.remove(WIFI_NVS_SSID_KEY) ||
                          !preferences.isKey(WIFI_NVS_SSID_KEY)) && rollbackOK;
        }

        if (hadOldPassword) {
            const size_t restored = preferences.putString(
                WIFI_NVS_PASS_KEY,
                oldPassword);

            const bool passwordRestored = oldPassword.isEmpty()
                                              ? preferences.isKey(WIFI_NVS_PASS_KEY)
                                              : restored == oldPassword.length();

            rollbackOK = passwordRestored && rollbackOK;
        } else {
            rollbackOK = (preferences.remove(WIFI_NVS_PASS_KEY) ||
                          !preferences.isKey(WIFI_NVS_PASS_KEY)) && rollbackOK;
        }

        if (!rollbackOK) {
            Serial.println("[WIFI] WARNING: NVS rollback was not fully successful.");
        }

        preferences.end();
        WiFi.disconnect(false, false);
        return false;
    }

    preferences.end();

    _ssid = ssid;
    _password = password;
    _connected = false;
    _lastReconnectAttempt = 0;

    connectionNotificationPending = telegramBot.isReady();
    lastNotificationAttempt = 0;

    Serial.println("[WIFI] Credentials saved successfully.");

    // Setup AP is disabled by loop() only after the HTTP response is sent.
    return true;
}

bool WiFiManager::clearCredentials()
{
    Preferences preferences;

    if (!preferences.begin(WIFI_NVS_NAMESPACE, false)) {
        Serial.println("[WIFI] Cannot open NVS to clear credentials.");
        return false;
    }

    const bool result = preferences.clear();
    preferences.end();

    if (result) {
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
    if (_ssid.isEmpty()) {
        return false;
    }

    WiFi.mode(WIFI_STA);
    WiFi.begin(_ssid.c_str(), _password.c_str());

    const uint32_t startedAt = millis();

    Serial.printf("[WIFI] Connecting to %s", _ssid.c_str());

    while (WiFi.status() != WL_CONNECTED &&
           millis() - startedAt < WIFI_CONNECT_TIMEOUT_MS) {
        delay(250);
        Serial.print(".");
    }

    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        _connected = false;
        connectionNotificationPending = true;
        lastNotificationAttempt = 0;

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

    const bool result = WiFi.softAP(
        secrets::WIFI_AP_SSID,
        secrets::WIFI_AP_PASSWORD,
        WIFI_AP_CHANNEL,
        false,
        WIFI_AP_MAX_CLIENTS);

    _configMode = result;

    if (result) {
        Serial.println("[WIFI] Setup AP started.");
        Serial.printf("[WIFI] SSID: %s\n", secrets::WIFI_AP_SSID);
        Serial.printf("[WIFI] IP: %s\n", WiFi.softAPIP().toString().c_str());
    } else {
        Serial.println("[WIFI] Failed to start setup AP.");
    }
}

void WiFiManager::stopConfigAP()
{
    if (!_configMode) {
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
    if (WiFi.status() == WL_CONNECTED) {
        return WiFi.localIP().toString();
    }

    if (_configMode) {
        return WiFi.softAPIP().toString();
    }

    return "";
}

String WiFiManager::getSSID() const
{
    if (WiFi.status() == WL_CONNECTED) {
        return WiFi.SSID();
    }

    return _ssid;
}
String WiFiManager::getHostname() const
{
    return currentHostname;
}

bool WiFiManager::saveHostname(const String &hostname)
{
    if (!isValidHostname(hostname))
    {
        Serial.println("[MDNS] Invalid hostname.");
        return false;
    }

    Preferences preferences;

    if (!preferences.begin(HOSTNAME_NVS_NAMESPACE, false))
    {
        Serial.println("[MDNS] Cannot open NVS for writing.");
        return false;
    }

    const size_t written =
        preferences.putString(HOSTNAME_NVS_KEY, hostname);

    preferences.end();

    if (written != hostname.length())
    {
        Serial.println("[MDNS] Failed to save hostname.");
        return false;
    }

    if (mdnsStarted)
    {
        MDNS.end();
        mdnsStarted = false;
        lastMdnsAttempt = 0;
    }

    currentHostname = hostname;

    if (WiFi.status() == WL_CONNECTED)
    {
        if (MDNS.begin(currentHostname.c_str()))
        {
            mdnsStarted = true;
            MDNS.addService("http", "tcp", WEB_SERVER_PORT);

            Serial.printf(
                "[MDNS] New hostname: http://%s.local\n",
                currentHostname.c_str());
        }
        else
        {
            Serial.println("[MDNS] Failed to restart mDNS.");
        }
    }

    return true;
}
