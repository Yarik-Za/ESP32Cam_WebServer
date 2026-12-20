#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <stdlib.h>
#include <limits.h>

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

    String jsonBool(bool value)
    {
        return value ? "true" : "false";
    }

    String jsonEscape(const String &value)
    {
        String result;
        result.reserve(value.length() + 8);

        for (size_t i = 0; i < value.length(); i++)
        {
            char c = value[i];

            switch (c)
            {
            case '"':
                result += "\\\"";
                break;

            case '\\':
                result += "\\\\";
                break;

            case '\n':
                result += "\\n";
                break;

            case '\r':
                result += "\\r";
                break;

            case '\t':
                result += "\\t";
                break;

            default:
                if (static_cast<uint8_t>(c) < 0x20)
                {
                    result += ' ';
                }
                else
                {
                    result += c;
                }
                break;
            }
        }

        return result;
    }

    bool parseInteger(const String &value, int &result)
    {
        if (value.isEmpty())
        {
            return false;
        }

        for (size_t i = 0; i < value.length(); i++)
        {
            if (i == 0 && value[i] == '-')
            {
                if (value.length() == 1)
                {
                    return false;
                }

                continue;
            }

            if (value[i] < '0' || value[i] > '9')
            {
                return false;
            }
        }

        char *end = nullptr;
        long parsed = strtol(value.c_str(), &end, 10);

        if (end == value.c_str() || *end != '\0' ||
            parsed < INT_MIN || parsed > INT_MAX)
        {
            return false;
        }

        result = static_cast<int>(parsed);
        return true;
    }

    void processStream()
    {
        if (!streamClient || !streamClient.connected())
        {
            streamClient.stop();

            WiFiClient newClient = streamServer.accept();

            if (newClient)
            {
                newClient.setTimeout(1000);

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
                        "Cache-Control: no-store, no-cache, must-revalidate\r\n"
                        "Pragma: no-cache\r\n"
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
            streamClient.stop();
            return;
        }

        camera_fb_t *frame = cameraManager.getFrame();

        if (frame == nullptr)
        {
            return;
        }

        const size_t frameLength = frame->len;

        streamClient.printf(
            "--%s\r\n"
            "Content-Type: image/jpeg\r\n"
            "Content-Length: %u\r\n\r\n",
            STREAM_BOUNDARY,
            static_cast<unsigned int>(frameLength));

        size_t written = streamClient.write(frame->buf, frameLength);

        streamClient.print("\r\n");

        cameraManager.returnFrame(frame);

        if (written != frameLength || !streamClient.connected())
        {
            streamClient.stop();
        }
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

    _server.on(
        WEB_ROOT_PATH,
        HTTP_GET,
        [this]()
        {
            handleRoot();
        });

    _server.on(
        WEB_STREAM_PATH,
        HTTP_GET,
        [this]()
        {
            handleStream();
        });

    _server.on(
        WEB_STATUS_PATH,
        HTTP_GET,
        [this]()
        {
            handleStatus();
        });

    _server.on(
        WEB_START_PATH,
        HTTP_POST,
        [this]()
        {
            handleStart();
        });

    _server.on(
        WEB_STOP_PATH,
        HTTP_POST,
        [this]()
        {
            handleStop();
        });

    _server.on(
        WEB_FLASH_PATH,
        HTTP_POST,
        [this]()
        {
            handleFlash();
        });

    _server.on(
        WEB_SETTINGS_PATH,
        HTTP_POST,
        [this]()
        {
            handleSettings();
        });

    _server.on(
        "/api/scan",
        HTTP_GET,
        [this]()
        {
            handleScan();
        });

    _server.onNotFound(
        [this]()
        {
            handleNotFound();
        });

    _server.begin();

    streamServer.begin();
    streamServer.setNoDelay(true);

    Serial.printf(
        "[WEB] Control server: port %u\n",
        WEB_SERVER_PORT);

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

        if (file && file.size() > 0)
        {
            _server.streamFile(file, "text/html");
            file.close();
            return;
        }

        if (file)
        {
            file.close();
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
    String ip = wifiManager.getIP();

    if (ip.isEmpty())
    {
        sendJson(
            503,
            "{\"success\":false,\"error\":\"Wi-Fi unavailable\"}");

        return;
    }

    String url = "http://" + ip + ":81/stream";

    _server.sendHeader("Location", url, true);
    _server.send(302, "text/plain", "Redirecting to camera stream.");
}

void WebServerManager::handleStatus()
{
    String json = "{";

    json += "\"connected\":";
    json += jsonBool(wifiManager.isConnected());
    json += ",";

    json += "\"configMode\":";
    json += jsonBool(wifiManager.isConfigMode());
    json += ",";

    json += "\"ip\":\"";
    json += jsonEscape(wifiManager.getIP());
    json += "\",";

    json += "\"ssid\":\"";
    json += jsonEscape(wifiManager.getSSID());
    json += "\",";

    json += "\"cameraReady\":";
    json += jsonBool(cameraManager.isReady());
    json += ",";

    json += "\"streaming\":";
    json += jsonBool(cameraManager.isStreaming());
    json += ",";

    json += "\"flash\":";
    json += String(cameraManager.getFlash());
    json += ",";

    json += "\"quality\":";
    json += String(cameraManager.getQuality());
    json += ",";

    json += "\"frameSize\":";
    json += String(static_cast<int>(cameraManager.getFrameSize()));

    json += "}";

    sendJson(200, json);
}

void WebServerManager::handleStart()
{
    if (!cameraManager.isReady())
    {
        sendJson(
            503,
            "{\"success\":false,\"error\":\"Camera is not ready\"}");

        return;
    }

    cameraManager.startStream();

    if (!cameraManager.isStreaming())
    {
        sendJson(
            500,
            "{\"success\":false,\"error\":\"Failed to start camera stream\"}");

        return;
    }

    sendJson(
        200,
        "{\"success\":true,\"streaming\":true}");
}

void WebServerManager::handleStop()
{
    cameraManager.stopStream();

    if (streamClient)
    {
        streamClient.stop();
    }

    sendJson(
        200,
        "{\"success\":true,\"streaming\":false}");
}

void WebServerManager::handleFlash()
{
    if (!_server.hasArg("brightness"))
    {
        sendJson(
            400,
            "{\"success\":false,\"error\":\"Missing brightness\"}");

        return;
    }

    int brightness = 0;

    if (!parseInteger(_server.arg("brightness"), brightness) ||
        brightness < 0 ||
        brightness > FLASH_MAX_BRIGHTNESS)
    {
        sendJson(
            400,
            "{\"success\":false,\"error\":\"Invalid brightness\"}");

        return;
    }

    if (!cameraManager.setFlash(static_cast<uint8_t>(brightness)))
    {
        sendJson(
            500,
            "{\"success\":false,\"error\":\"Failed to set flash brightness\"}");

        return;
    }

    sendJson(
        200,
        "{\"success\":true}");
}

void WebServerManager::handleSettings()
{
    bool hasQuality = _server.hasArg("quality");
    bool hasFrameSize = _server.hasArg("frame_size");
    bool hasSSID = _server.hasArg("ssid");

    int quality = cameraManager.getQuality();
    int frameSize = static_cast<int>(cameraManager.getFrameSize());

    if (hasQuality)
    {
        if (!parseInteger(_server.arg("quality"), quality) ||
            quality < CAMERA_MIN_QUALITY ||
            quality > CAMERA_MAX_QUALITY)
        {
            sendJson(
                400,
                "{\"success\":false,\"error\":\"Invalid JPEG quality\"}");

            return;
        }
    }

    if (hasFrameSize)
    {
        if (!parseInteger(_server.arg("frame_size"), frameSize) ||
            frameSize < FRAMESIZE_QQVGA ||
            frameSize > FRAMESIZE_UXGA)
        {
            sendJson(
                400,
                "{\"success\":false,\"error\":\"Invalid frame size\"}");

            return;
        }
    }

    if (hasSSID && _server.arg("ssid").isEmpty())
    {
        sendJson(
            400,
            "{\"success\":false,\"error\":\"SSID cannot be empty\"}");

        return;
    }

    uint8_t oldQuality = cameraManager.getQuality();
    //framesize_t oldFrameSize = cameraManager.getFrameSize();

    if (hasQuality &&
        !cameraManager.setQuality(static_cast<uint8_t>(quality)))
    {
        sendJson(
            500,
            "{\"success\":false,\"error\":\"Failed to apply JPEG quality\"}");

        return;
    }

    if (hasFrameSize &&
        !cameraManager.setFrameSize(static_cast<framesize_t>(frameSize)))
    {
        if (hasQuality)
        {
            cameraManager.setQuality(oldQuality);
        }

        sendJson(
            500,
            "{\"success\":false,\"error\":\"Failed to apply frame size\"}");

        return;
    }

    if (hasSSID)
    {
        String ssid = _server.arg("ssid");
        String password = _server.arg("password");

        if (!wifiManager.saveCredentials(ssid, password))
        {
            // Камерные настройки остаются применёнными:
            // ошибка подключения к Wi-Fi не отменяет их.
            sendJson(
                400,
                "{\"success\":false,\"error\":\"Wi-Fi connection failed. Previous credentials were preserved.\"}");

            return;
        }

        // Точка настройки отключится в WiFiManager::loop()
        // после отправки этого HTTP-ответа.
        sendJson(
            200,
            "{\"success\":true,\"wifiConnected\":true}");

        return;
    }

    sendJson(
        200,
        "{\"success\":true}");
}

void WebServerManager::handleScan()
{
    Serial.println("[WIFI] Scanning networks...");

    WiFi.scanDelete();

    int networkCount = WiFi.scanNetworks(false, true);

    if (networkCount < 0)
    {
        WiFi.scanDelete();

        sendJson(
            500,
            "{\"success\":false,\"error\":\"Wi-Fi scan failed\"}");

        return;
    }

    String json = "{\"success\":true,\"networks\":[";

    bool firstNetwork = true;
    int visibleNetworkCount = 0;

    for (int i = 0; i < networkCount; i++)
    {
        String ssid = WiFi.SSID(i);

        if (ssid.isEmpty())
        {
            continue;
        }

        if (!firstNetwork)
        {
            json += ",";
        }

        firstNetwork = false;
        visibleNetworkCount++;

        int rssi = WiFi.RSSI(i);

        bool secure =
            WiFi.encryptionType(i) != WIFI_AUTH_OPEN;

        json += "{";

        json += "\"ssid\":\"";
        json += jsonEscape(ssid);
        json += "\",";

        json += "\"rssi\":";
        json += String(rssi);
        json += ",";

        json += "\"secure\":";
        json += jsonBool(secure);

        json += "}";
    }

    json += "]}";

    WiFi.scanDelete();

    sendJson(200, json);

    Serial.printf(
        "[WIFI] Found %d visible networks.\n",
        visibleNetworkCount);
}

void WebServerManager::handleNotFound()
{
    sendJson(
        404,
        "{\"success\":false,\"error\":\"Not found\"}");
}

void WebServerManager::sendJson(
    int statusCode,
    const String &json)
{
    _server.sendHeader(
        "Access-Control-Allow-Origin",
        "*");

    _server.sendHeader(
        "Cache-Control",
        "no-cache, no-store, must-revalidate");

    _server.send(
        statusCode,
        "application/json",
        json);
}