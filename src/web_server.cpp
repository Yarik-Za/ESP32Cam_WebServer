#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>

#include "web_server.h"
#include "camera_manager.h"
#include "wifi_manager.h"
#include "config.h"

WebServerManager webServer;

namespace
{
    WiFiServer streamServer(81);
    WiFiClient streamClient;

    const char *STREAM_BOUNDARY = "frame";

    bool filesystemReady = false;

    void processStream()
    {
        if (!streamClient || !streamClient.connected())
        {
            streamClient.stop();

            WiFiClient newClient = streamServer.available();

            if (newClient)
            {
                String request = newClient.readStringUntil('\n');
                request.trim();

                while (newClient.connected())
                {
                    String line = newClient.readStringUntil('\n');
                    if (line == "\r" || line.length() == 0)
                    {
                        break;
                    }
                }

                if (request.startsWith("GET /stream "))
                {
                    streamClient = newClient;

                    streamClient.print(
                        "HTTP/1.1 200 OK\r\n"
                        "Access-Control-Allow-Origin: *\r\n"
                        "Cache-Control: no-cache\r\n"
                        "Connection: close\r\n"
                        "Content-Type: multipart/x-mixed-replace; boundary=");
                    streamClient.print(STREAM_BOUNDARY);
                    streamClient.print("\r\n\r\n");
                }
                else
                {
                    newClient.print(
                        "HTTP/1.1 404 Not Found\r\n"
                        "Connection: close\r\n\r\n");
                    newClient.stop();
                }
            }
        }

        if (!streamClient || !streamClient.connected())
        {
            return;
        }

        if (!cameraManager.isStreaming())
        {
            delay(10);
            return;
        }

        camera_fb_t *frame = cameraManager.getFrame();

        if (frame == nullptr)
        {
            return;
        }

        streamClient.printf(
            "--%s\r\n"
            "Content-Type: image/jpeg\r\n"
            "Content-Length: %u\r\n\r\n",
            STREAM_BOUNDARY,
            static_cast<unsigned int>(frame->len));

        size_t written = streamClient.write(frame->buf, frame->len);
        streamClient.print("\r\n");

        cameraManager.returnFrame(frame);

        if (written == 0 || !streamClient.connected())
        {
            streamClient.stop();
        }
    }

    String jsonBool(bool value)
    {
        return value ? "true" : "false";
    }
}

void WebServerManager::begin()
{
    Serial.println("[WEB] Starting web server...");

    filesystemReady = LittleFS.begin(
        FILESYSTEM_FORMAT_ON_FAIL,
        "/littlefs",
        10,
        "storage");

    if (filesystemReady)
    {
        Serial.println("[WEB] LittleFS mounted.");
    }
    else
    {
        Serial.println("[WEB] LittleFS mount failed.");
    }

    _server.on(WEB_ROOT_PATH, HTTP_GET,
               [this]()
               { handleRoot(); });

    _server.on(WEB_STREAM_PATH, HTTP_GET,
               [this]()
               { handleStream(); });

    _server.on(WEB_STATUS_PATH, HTTP_GET,
               [this]()
               { handleStatus(); });

    _server.on(WEB_START_PATH, HTTP_POST,
               [this]()
               { handleStart(); });

    _server.on(WEB_STOP_PATH, HTTP_POST,
               [this]()
               { handleStop(); });

    _server.on(WEB_FLASH_PATH, HTTP_POST,
               [this]()
               { handleFlash(); });

    _server.on(WEB_SETTINGS_PATH, HTTP_POST,
               [this]()
               { handleSettings(); });

    _server.onNotFound(
        [this]()
        { handleNotFound(); });

    _server.begin();

    streamServer.begin();
    streamServer.setNoDelay(true);

    Serial.printf("[WEB] Control server: port %u\n", WEB_SERVER_PORT);
    Serial.println("[WEB] Stream server: port 81");
}

void WebServerManager::loop()
{
    _server.handleClient();
    processStream();
}

void WebServerManager::handleRoot()
{
    if (filesystemReady && LittleFS.exists(FILESYSTEM_INDEX_FILE))
    {
        File file = LittleFS.open(FILESYSTEM_INDEX_FILE, "r");

        if (file)
        {
            _server.streamFile(file, "text/html");
            file.close();
            return;
        }
    }

    _server.send(
        200,
        "text/html; charset=utf-8",
        "<!DOCTYPE html><html><head>"
        "<meta charset='UTF-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>ESP32-CAM</title></head><body>"
        "<h1>ESP32-CAM</h1>"
        "<p>Web interface is not installed.</p>"
        "<p>Setup AP: ESP32-CAM-Setup</p>"
        "</body></html>");
}

void WebServerManager::handleStream()
{
    String url = "http://" + WiFi.localIP().toString() + ":81/stream";

    _server.sendHeader("Location", url, true);
    _server.send(302, "text/plain", "Redirecting to camera stream.");
}

void WebServerManager::handleStatus()
{
    String json = "{";

    json += "\"connected\":" + jsonBool(wifiManager.isConnected()) + ",";
    json += "\"configMode\":" + jsonBool(wifiManager.isConfigMode()) + ",";
    json += "\"ip\":\"" + wifiManager.getIP() + "\",";
    json += "\"ssid\":\"" + wifiManager.getSSID() + "\",";
    json += "\"cameraReady\":" + jsonBool(cameraManager.isReady()) + ",";
    json += "\"streaming\":" + jsonBool(cameraManager.isStreaming()) + ",";
    json += "\"flash\":" + String(cameraManager.getFlash()) + ",";
    json += "\"quality\":" + String(cameraManager.getQuality());
    json += "}";

    sendJson(200, json);
}

void WebServerManager::handleStart()
{
    cameraManager.startStream();
    sendJson(200, "{\"success\":true,\"streaming\":true}");
}

void WebServerManager::handleStop()
{
    cameraManager.stopStream();
    sendJson(200, "{\"success\":true,\"streaming\":false}");
}

void WebServerManager::handleFlash()
{
    if (!_server.hasArg("brightness"))
    {
        sendJson(400, "{\"success\":false,\"error\":\"Missing brightness\"}");
        return;
    }

    int brightness = _server.arg("brightness").toInt();

    if (brightness < 0 || brightness > FLASH_MAX_BRIGHTNESS)
    {
        sendJson(400, "{\"success\":false,\"error\":\"Invalid brightness\"}");
        return;
    }

    cameraManager.setFlash(static_cast<uint8_t>(brightness));

    sendJson(200, "{\"success\":true}");
}

void WebServerManager::handleSettings()
{
    bool success = true;

    if (_server.hasArg("quality"))
    {
        int quality = _server.arg("quality").toInt();

        if (quality < CAMERA_MIN_QUALITY ||
            quality > CAMERA_MAX_QUALITY)
        {
            success = false;
        }
        else
        {
            success = cameraManager.setQuality(
                static_cast<uint8_t>(quality));
        }
    }

    if (_server.hasArg("frame_size"))
    {
        int frameSize = _server.arg("frame_size").toInt();

        if (frameSize < FRAMESIZE_QQVGA ||
            frameSize > FRAMESIZE_UXGA)
        {
            success = false;
        }
        else
        {
            success = cameraManager.setFrameSize(
                          static_cast<framesize_t>(frameSize)) &&
                      success;
        }
    }

    if (_server.hasArg("ssid"))
    {
        String ssid = _server.arg("ssid");
        String password = _server.arg("password");

        success = wifiManager.saveCredentials(ssid, password) && success;
    }

    if (!success)
    {
        sendJson(400, "{\"success\":false}");
        return;
    }

    sendJson(200, "{\"success\":true}");
}

void WebServerManager::handleNotFound()
{
    sendJson(404, "{\"success\":false,\"error\":\"Not found\"}");
}

void WebServerManager::sendJson(
    int statusCode,
    const String &json)
{
    _server.sendHeader("Access-Control-Allow-Origin", "*");
    _server.sendHeader("Cache-Control", "no-cache");
    _server.send(statusCode, "application/json", json);
}
