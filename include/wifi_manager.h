#pragma once

#include <Arduino.h>
#include <WiFi.h>

class WiFiManager {
public:
    bool begin();
    void loop();

    bool isConnected() const;
    bool isConfigMode() const;

    String getIP() const;
    String getSSID() const;
    String getHostname() const;
    bool saveHostname(const String &hostname);

    bool saveCredentials(const String& ssid, const String& password);
    bool clearCredentials();

private:
    bool _connected = false;
    bool _configMode = false;

    uint32_t _lastReconnectAttempt = 0;

    String _ssid;
    String _password;

    bool loadCredentials();
    bool connectToWiFi();
    void startConfigAP();
    void stopConfigAP();
};

extern WiFiManager wifiManager;