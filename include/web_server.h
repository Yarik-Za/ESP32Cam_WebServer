
#pragma once

#include <Arduino.h>
#include <WebServer.h>


class WebServerManager
{
public:
    void begin();
    void loop();

private:
    WebServer _server{80};

    void handleRoot();
    void handleStream();
    void handleStatus();

    void handleStart();
    void handleStop();
    void handleFlash();
    void handleSettings();
    void handleHostname();

    void handleNotFound();
    void sendJson(int statusCode, const String &json);

    void handleScan();
};

extern WebServerManager webServer;
