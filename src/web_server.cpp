#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <stdlib.h>
#include <limits.h>
#include <errno.h>
#include <math.h>

#include "web_server.h"
#include "camera_manager.h"
#include "wifi_manager.h"
#include "config.h"
#include "input_validation.h"
#include "stream_state.h"
#include "reset_reason.h"

WebServerManager webServer;

namespace
{
    WiFiServer streamServer(81);
    WiFiClient streamClient;

    const char *STREAM_BOUNDARY = "frame";
    bool filesystemReady = false;

    // Независимый жёсткий предел яркости вспышки.
    constexpr int SAFE_FLASH_MAX_BRIGHTNESS = 50;

    // Ограничения MJPEG-сервера, чтобы один медленный или неисправный
    // клиент не мог надолго занять главный цикл.
    constexpr uint32_t STREAM_REQUEST_TIMEOUT_MS = 1000;
    constexpr uint32_t STREAM_SEND_TIMEOUT_MS = 3000;
    constexpr size_t STREAM_REQUEST_LINE_MAX = 256;
    constexpr size_t STREAM_HEADER_LINE_MAX = 1024;
    constexpr uint8_t STREAM_HEADER_LINES_MAX = 40;
    constexpr size_t STREAM_WRITE_CHUNK = 4096;
    constexpr uint8_t STREAM_MAX_FRAME_FAILURES = 3;

    // Если камера включена, а клиента потока нет дольше этого времени
    // (вкладку закрыли, пропал Wi-Fi), камера выключается, чтобы не греться.
    constexpr uint32_t STREAM_IDLE_TIMEOUT_MS = 10000;

    StreamState streamState;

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
            const char c = value[i];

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
        return InputValidation::parseInteger(value.c_str(), result);
    }

    bool timeExpired(uint32_t startedAt, uint32_t timeoutMs)
    {
        return millis() - startedAt >= timeoutMs;
    }

    bool writeAll(
        WiFiClient &client,
        const uint8_t *data,
        size_t length,
        uint32_t timeoutMs = STREAM_SEND_TIMEOUT_MS)
    {
        const uint32_t startedAt = millis();
        size_t totalWritten = 0;

        while (totalWritten < length && client.connected())
        {
            if (timeExpired(startedAt, timeoutMs))
            {
                return false;
            }

            const size_t remaining = length - totalWritten;
            const size_t chunk =
                remaining < STREAM_WRITE_CHUNK ? remaining : STREAM_WRITE_CHUNK;

            const size_t written = client.write(data + totalWritten, chunk);

            if (written == 0)
            {
                return false;
            }

            totalWritten += written;
        }

        return totalWritten == length;
    }

    // Читает одну строку HTTP-запроса с ограничением длины и времени.
    // Возвращает false при таймауте, обрыве или слишком длинной строке.
    bool readRequestLine(
        WiFiClient &client,
        String &line,
        size_t maxLength,
        uint32_t startedAt)
    {
        line = "";

        while (!timeExpired(startedAt, STREAM_REQUEST_TIMEOUT_MS))
        {
            if (!client.available())
            {
                if (!client.connected())
                {
                    return false;
                }

                delay(1);
                continue;
            }

            const char c = static_cast<char>(client.read());

            if (c == '\n')
            {
                return true;
            }

            if (c == '\r')
            {
                continue;
            }

            if (line.length() >= maxLength)
            {
                return false;
            }

            line += c;
        }

        return false;
    }

    bool writeAll(WiFiClient &client, const String &value)
    {
        return writeAll(
            client,
            reinterpret_cast<const uint8_t *>(value.c_str()),
            value.length());
    }

    bool isStreamRequest(const String &request)
    {
        return request.startsWith("GET /stream ") ||
               request.startsWith("GET /stream?");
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

                const uint32_t requestStartedAt = millis();

                String request;
                bool requestValid = readRequestLine(
                    newClient,
                    request,
                    STREAM_REQUEST_LINE_MAX,
                    requestStartedAt);

                String line;
                uint8_t headerLines = 0;

                while (requestValid)
                {
                    if (!readRequestLine(
                            newClient,
                            line,
                            STREAM_HEADER_LINE_MAX,
                            requestStartedAt) ||
                        ++headerLines > STREAM_HEADER_LINES_MAX)
                    {
                        requestValid = false;
                        break;
                    }

                    if (line.isEmpty())
                    {
                        break;
                    }
                }

                if (requestValid && isStreamRequest(request))
                {
                    Serial.printf("[STREAM] Client connected: %s\n", request.c_str());

                    streamClient = newClient;
                    streamClient.setTimeout(1000);
                    streamState.onClientConnected();

                    String response =
                        "HTTP/1.1 200 OK\r\n"
                        "Access-Control-Allow-Origin: *\r\n"
                        "Cache-Control: no-store, no-cache, must-revalidate\r\n"
                        "Pragma: no-cache\r\n"
                        "Connection: close\r\n"
                        "Content-Type: multipart/x-mixed-replace; boundary=";

                    response += STREAM_BOUNDARY;
                    response += "\r\n\r\n";

                    if (!writeAll(streamClient, response))
                    {
                        Serial.println("[STREAM] Failed to send HTTP response.");
                        streamClient.stop();
                        return;
                    }

                    Serial.println("[STREAM] MJPEG response started.");
                }
                else
                {
                    Serial.printf(
                        "[STREAM] Rejected request: %s (%u chars, %u ms, %s)\n",
                        requestValid ? request.c_str() : "invalid or timed out",
                        static_cast<unsigned int>(request.length()),
                        static_cast<unsigned int>(millis() - requestStartedAt),
                        newClient.connected() ? "client still open" : "client closed");

                    newClient.print(
                        "HTTP/1.1 404 Not Found\r\n"
                        "Connection: close\r\n"
                        "Content-Length: 0\r\n\r\n");

                    newClient.stop();
                }
            }
        }

        if (!streamClient || !streamClient.connected())
        {
            if (streamState.shouldStopIdleCamera(
                    cameraManager.isStreaming(),
                    millis(),
                    STREAM_IDLE_TIMEOUT_MS))
            {
                Serial.println("[STREAM] No client for a long time. Stopping camera.");
                cameraManager.stopStream(StreamStopReason::Idle);
            }

            return;
        }

        if (!cameraManager.isStreaming())
        {
            Serial.println("[STREAM] Camera streaming is disabled.");
            streamClient.stop();
            return;
        }

        camera_fb_t *frame = cameraManager.getFrame();

        if (frame == nullptr)
        {
            const bool tooManyFailures =
                streamState.onFrameFailure(STREAM_MAX_FRAME_FAILURES);

            Serial.printf(
                "[STREAM] Failed to get camera frame (%u/%u).\n",
                static_cast<unsigned int>(streamState.frameFailures()),
                static_cast<unsigned int>(STREAM_MAX_FRAME_FAILURES));

            if (tooManyFailures)
            {
                Serial.println("[STREAM] Too many frame failures. Closing client.");
                streamClient.stop();
            }

            return;
        }

        streamState.onFrameSuccess();

        const size_t frameLength = frame->len;

        String header;
        header.reserve(100);
        header += "--";
        header += STREAM_BOUNDARY;
        header += "\r\nContent-Type: image/jpeg\r\nContent-Length: ";
        header += String(frameLength);
        header += "\r\n\r\n";

        const uint32_t sendStartedAt = millis();

        const bool headerWritten = writeAll(streamClient, header);

        const bool frameWritten = headerWritten &&
                                  writeAll(streamClient, frame->buf, frameLength);

        const bool trailerWritten = frameWritten &&
                                    writeAll(streamClient, String("\r\n"));

        cameraManager.returnFrame(frame);

        // Отличаем штатное закрытие соединения клиентом от таймаута или ошибки.
        const char *failReason = streamClient.connected()
                                     ? "send error or timeout"
                                     : "client closed connection";
        const unsigned int sendElapsedMs =
            static_cast<unsigned int>(millis() - sendStartedAt);

        if (!headerWritten)
        {
            Serial.printf(
                "[STREAM] Failed to send frame header: %s (%u ms).\n",
                failReason,
                sendElapsedMs);
        }
        else if (!frameWritten)
        {
            Serial.printf(
                "[STREAM] Failed to send JPEG frame (%u bytes): %s (%u ms).\n",
                static_cast<unsigned int>(frameLength),
                failReason,
                sendElapsedMs);
        }
        else if (!trailerWritten)
        {
            Serial.printf(
                "[STREAM] Failed to send frame trailer: %s (%u ms).\n",
                failReason,
                sendElapsedMs);
        }
        else if (!streamClient.connected())
        {
            Serial.println("[STREAM] Client disconnected.");
        }
        else
        {
            return;
        }

        streamClient.stop();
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

    _server.on(WEB_ROOT_PATH, HTTP_GET, [this]()
               { handleRoot(); });
    _server.on(WEB_STREAM_PATH, HTTP_GET, [this]()
               { handleStream(); });
    _server.on(WEB_STATUS_PATH, HTTP_GET, [this]()
               { handleStatus(); });
    _server.on(WEB_START_PATH, HTTP_POST, [this]()
               { handleStart(); });
    _server.on(WEB_STOP_PATH, HTTP_POST, [this]()
               { handleStop(); });
    _server.on(WEB_FLASH_PATH, HTTP_POST, [this]()
               { handleFlash(); });
    _server.on(WEB_SETTINGS_PATH, HTTP_POST, [this]()
               { handleSettings(); });
    _server.on("/api/hostname", HTTP_POST, [this]()
               { handleHostname(); });
    _server.on("/api/scan", HTTP_GET, [this]()
               { handleScan(); });
    _server.onNotFound([this]()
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
    const String ip = wifiManager.getIP();

    if (ip.isEmpty())
    {
        sendJson(503, "{\"success\":false,\"error\":\"Wi-Fi unavailable\"}");
        return;
    }

    const String url = "http://" + ip + ":81/stream";
    _server.sendHeader("Location", url, true);
    _server.send(302, "text/plain", "Redirecting to camera stream.");
}

void WebServerManager::handleStatus()
{
    const float chipTemperature = temperatureRead();

    String json = "{";
    json += "\"connected\":" + jsonBool(wifiManager.isConnected()) + ",";
    json += "\"configMode\":" + jsonBool(wifiManager.isConfigMode()) + ",";
    json += "\"ip\":\"" + jsonEscape(wifiManager.getIP()) + "\",";
    json += "\"ssid\":\"" + jsonEscape(wifiManager.getSSID()) + "\",";
    json += "\"hostname\":\"" + jsonEscape(wifiManager.getHostname()) + "\",";
    json += "\"cameraReady\":" + jsonBool(cameraManager.isReady()) + ",";
    json += "\"streaming\":" + jsonBool(cameraManager.isStreaming()) + ",";
    json += "\"uptime\":" + String(millis() / 1000) + ",";
    json += "\"resetReason\":\"" + String(resetReasonName(esp_reset_reason())) + "\",";
    json += "\"stopReason\":\"" + String(stopReasonName(cameraManager.getStopReason())) + "\",";
    json += "\"flash\":" + String(cameraManager.getFlash()) + ",";
    json += "\"quality\":" + String(cameraManager.getQuality()) + ",";
    json += "\"frameSize\":" + String(static_cast<int>(cameraManager.getFrameSize())) + ",";
    json += "\"hmirror\":" + jsonBool(cameraManager.getHorizontalMirror()) + ",";
    json += "\"vflip\":" + jsonBool(cameraManager.getVerticalFlip()) + ",";
    json += "\"temperature\":";

    if (isfinite(chipTemperature))
    {
        json += String(chipTemperature, 1);
    }
    else
    {
        json += "null";
    }

    json += "}";

    sendJson(200, json);
}

void WebServerManager::handleStart()
{
    if (!cameraManager.isReady())
    {
        sendJson(503, "{\"success\":false,\"error\":\"Camera is not ready\"}");
        return;
    }

    cameraManager.startStream();

    if (!cameraManager.isStreaming())
    {
        sendJson(500, "{\"success\":false,\"error\":\"Failed to start camera stream\"}");
        return;
    }

    sendJson(200, "{\"success\":true,\"streaming\":true}");
}

void WebServerManager::handleStop()
{
    if (streamClient)
    {
        streamClient.stop();
    }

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

    int brightness = 0;

    if (!parseInteger(_server.arg("brightness"), brightness) ||
        brightness < 0 || brightness > SAFE_FLASH_MAX_BRIGHTNESS)
    {
        sendJson(400, "{\"success\":false,\"error\":\"Brightness must be between 0 and 50\"}");
        return;
    }

    if (!cameraManager.setFlash(static_cast<uint8_t>(brightness)))
    {
        sendJson(500, "{\"success\":false,\"error\":\"Failed to set flash brightness\"}");
        return;
    }

    sendJson(200, "{\"success\":true}");
}

void WebServerManager::handleSettings()
{
    const bool hasQuality = _server.hasArg("quality");
    const bool hasFrameSize = _server.hasArg("frame_size");
    const bool hasSSID = _server.hasArg("ssid");
    const bool hasHMirror = _server.hasArg("hmirror");
    const bool hasVFlip = _server.hasArg("vflip");

    int quality = cameraManager.getQuality();
    int frameSize = static_cast<int>(cameraManager.getFrameSize());
    int hMirror = cameraManager.getHorizontalMirror() ? 1 : 0;
    int vFlip = cameraManager.getVerticalFlip() ? 1 : 0;

    if (hasQuality)
    {
        if (!parseInteger(_server.arg("quality"), quality) ||
            quality < CAMERA_MIN_QUALITY || quality > CAMERA_MAX_QUALITY)
        {
            sendJson(400, "{\"success\":false,\"error\":\"Invalid JPEG quality\"}");
            return;
        }
    }

    if (hasFrameSize)
    {
        if (!parseInteger(_server.arg("frame_size"), frameSize) ||
            frameSize < FRAMESIZE_QQVGA || frameSize > FRAMESIZE_UXGA)
        {
            sendJson(400, "{\"success\":false,\"error\":\"Invalid frame size\"}");
            return;
        }
    }

    if (hasHMirror)
    {
        if (!parseInteger(_server.arg("hmirror"), hMirror) ||
            (hMirror != 0 && hMirror != 1))
        {
            sendJson(400, "{\"success\":false,\"error\":\"Invalid horizontal mirror value\"}");
            return;
        }
    }

    if (hasVFlip)
    {
        if (!parseInteger(_server.arg("vflip"), vFlip) ||
            (vFlip != 0 && vFlip != 1))
        {
            sendJson(400, "{\"success\":false,\"error\":\"Invalid vertical flip value\"}");
            return;
        }
    }

    if (hasSSID && _server.arg("ssid").isEmpty())
    {
        sendJson(400, "{\"success\":false,\"error\":\"SSID cannot be empty\"}");
        return;
    }

    const uint8_t oldQuality = cameraManager.getQuality();

    if (hasQuality && !cameraManager.setQuality(static_cast<uint8_t>(quality)))
    {
        sendJson(500, "{\"success\":false,\"error\":\"Failed to apply JPEG quality\"}");
        return;
    }

    if (hasFrameSize &&
        !cameraManager.setFrameSize(static_cast<framesize_t>(frameSize)))
    {
        if (hasQuality && !cameraManager.setQuality(oldQuality))
        {
            Serial.println("[WEB] WARNING: Failed to restore previous JPEG quality.");
        }

        sendJson(500, "{\"success\":false,\"error\":\"Failed to apply frame size\"}");
        return;
    }

    if (hasHMirror && !cameraManager.setHorizontalMirror(hMirror != 0))
    {
        sendJson(500, "{\"success\":false,\"error\":\"Failed to set horizontal mirror\"}");
        return;
    }

    if (hasVFlip && !cameraManager.setVerticalFlip(vFlip != 0))
    {
        sendJson(500, "{\"success\":false,\"error\":\"Failed to set vertical flip\"}");
        return;
    }

    if (hasSSID)
    {
        const String ssid = _server.arg("ssid");
        const String password = _server.arg("password");

        if (!wifiManager.saveCredentials(ssid, password))
        {
            sendJson(
                400,
                "{\"success\":false,\"error\":\"Wi-Fi connection failed. Previous credentials were preserved.\"}");
            return;
        }

        sendJson(200, "{\"success\":true,\"wifiConnected\":true}");
        return;
    }

    sendJson(200, "{\"success\":true}");
}

void WebServerManager::handleHostname()
{
    if (!_server.hasArg("hostname"))
    {
        sendJson(400, "{\"success\":false,\"error\":\"Missing hostname\"}");
        return;
    }

    const String hostname = _server.arg("hostname");

    if (!wifiManager.saveHostname(hostname))
    {
        sendJson(400, "{\"success\":false,\"error\":\"Invalid hostname\"}");
        return;
    }

    sendJson(200, "{\"success\":true,\"hostname\":\"" +
                      jsonEscape(wifiManager.getHostname()) + "\"}");
}

void WebServerManager::handleScan()
{
    Serial.println("[WIFI] Scanning networks...");
    WiFi.scanDelete();

    const int networkCount = WiFi.scanNetworks(false, true);

    if (networkCount < 0)
    {
        WiFi.scanDelete();
        sendJson(500, "{\"success\":false,\"error\":\"Wi-Fi scan failed\"}");
        return;
    }

    String json = "{\"success\":true,\"networks\":[";
    bool firstNetwork = true;
    int visibleNetworkCount = 0;

    for (int i = 0; i < networkCount; i++)
    {
        const String ssid = WiFi.SSID(i);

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

        json += "{";
        json += "\"ssid\":\"" + jsonEscape(ssid) + "\",";
        json += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
        json += "\"secure\":" +
                jsonBool(WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
        json += "}";
    }

    json += "]}";
    WiFi.scanDelete();

    sendJson(200, json);
    Serial.printf("[WIFI] Found %d visible networks.\n", visibleNetworkCount);
}

void WebServerManager::handleNotFound()
{
    const String uri = _server.uri();
    const char *contentType = nullptr;

    if (uri == "/css/style.css")
    {
        contentType = "text/css";
    }
    else if (uri == "/js/state.js" || uri == "/js/api.js" || uri == "/js/camera.js" || uri == "/js/settings.js" || uri == "/js/wifi.js" || uri == "/js/app.js" || uri == "/js/hostname.js")
    {
        contentType = "application/javascript";
    }

    if (filesystemReady && contentType != nullptr && LittleFS.exists(uri.c_str()))
    {
        File file = LittleFS.open(uri.c_str(), "r");

        if (file)
        {
            _server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
            _server.streamFile(file, contentType);
            file.close();
            return;
        }
    }

    sendJson(404, "{\"success\":false,\"error\":\"Not found\"}");
}

void WebServerManager::sendJson(int statusCode, const String &json)
{
    _server.sendHeader("Access-Control-Allow-Origin", "*");
    _server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    _server.send(statusCode, "application/json", json);
}