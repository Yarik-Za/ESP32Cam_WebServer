
#include <Arduino.h>

#include "config.h"
#include "wifi_manager.h"
#include "telegram_bot.h"
#include "camera_manager.h"
#include "web_server.h"
#include "reset_reason.h"

// =====================================================
// Инициализация ESP32-CAM
// =====================================================

void setup()
{
    Serial.begin(SERIAL_BAUD_RATE);
    delay(500);

    Serial.println();
    Serial.println("================================");
    Serial.println("       ESP32-CAM STARTUP");
    Serial.println("================================");

    Serial.printf("[BOOT] Reset reason: %s\n", resetReasonName(esp_reset_reason()));

    // 1. Запускаем Wi-Fi и подключаемся к сохранённой сети.
    // Если настройки отсутствуют — поднимается точка доступа.
    Serial.println("[BOOT] Initializing Wi-Fi...");

    if (!wifiManager.begin())
    {
        Serial.println("[BOOT] Wi-Fi initialization failed.");
    }

    // 2. Инициализируем Telegram.
    // Вызываем после Wi-Fi, чтобы менеджер уже знал состояние сети.
    Serial.println("[BOOT] Initializing Telegram...");

    telegramBot.begin();

    // 3. Инициализируем камеру.
    // Ошибка камеры не должна останавливать веб-сервер.
    Serial.println("[BOOT] Initializing camera...");

    if (!cameraManager.begin())
    {
        Serial.println("[BOOT] Camera initialization failed.");
        Serial.println("[BOOT] Web interface will remain available.");
    }

    // 4. Запускаем веб-сервер и MJPEG-сервер.
    Serial.println("[BOOT] Initializing web server...");

    webServer.begin();

    Serial.println("================================");
    Serial.println("[BOOT] Startup sequence completed.");
    Serial.printf("[BOOT] Device: %s\n", DEVICE_NAME);
    Serial.printf(
        "[BOOT] Camera: %s\n",
        cameraManager.isReady() ? "READY" : "NOT READY");
    Serial.printf(
        "[BOOT] Telegram: %s\n",
        telegramBot.isReady() ? "READY" : "NOT CONFIGURED");
    Serial.printf(
        "[BOOT] Wi-Fi: %s\n",
        wifiManager.isConnected() ? "CONNECTED" : "CONFIGURATION MODE");
    Serial.printf(
        "[BOOT] IP: %s\n",
        wifiManager.getIP().c_str());
    Serial.println("================================");
}

// =====================================================
// Главный цикл
// =====================================================

void loop()
{
    // Поддерживаем Wi-Fi и переподключение.
    wifiManager.loop();

    // Останавливаем камеру сразу после потери Wi-Fi.
    static bool previousWiFiConnected = wifiManager.isConnected();
    const bool currentWiFiConnected = wifiManager.isConnected();

    if (previousWiFiConnected && !currentWiFiConnected)
    {
        Serial.println("[BOOT] Wi-Fi disconnected. Stopping camera stream.");
        cameraManager.stopStream(StreamStopReason::WifiLost);
    }

    previousWiFiConnected = currentWiFiConnected;

    // Обрабатываем команды Telegram.
    telegramBot.loop();

    // Обрабатываем HTTP-запросы и видеопоток.
    webServer.loop();

    // Даём системе время обслужить фоновые задачи.
    delay(2);
}
