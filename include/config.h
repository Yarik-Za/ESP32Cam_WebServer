
#pragma once

#include <Arduino.h>

// =====================================================
// ESP32-CAM: общая конфигурация проекта
// Плата: AI Thinker ESP32-CAM
// Камера: OV2640
// Flash: 4 MB
// =====================================================

// -----------------------------------------------------
// Общие параметры
// -----------------------------------------------------

#define DEVICE_NAME "ESP32-CAM"

constexpr uint32_t SERIAL_BAUD_RATE = 115200;

// -----------------------------------------------------
// Имя устройства в сети: http://<имя>.local
// Для второй камеры задайте другое (латиница, цифры, дефис).
// -----------------------------------------------------

#define DEVICE_HOSTNAME "cam"

// -----------------------------------------------------
// Wi-Fi Access Point для первоначальной настройки
// -----------------------------------------------------

#define WIFI_AP_SSID "ESP32-CAM-Setup"
#define WIFI_AP_PASSWORD "28173940"

constexpr uint8_t WIFI_AP_CHANNEL = 1;
constexpr uint8_t WIFI_AP_MAX_CLIENTS = 2;

// -----------------------------------------------------
// Wi-Fi домашней сети
// Данные хранятся в Preferences (NVS)
// -----------------------------------------------------

#define WIFI_NVS_NAMESPACE "wifi_config"
#define WIFI_NVS_SSID_KEY "ssid"
#define WIFI_NVS_PASS_KEY "password"

// -----------------------------------------------------
// IP-адрес точки доступа
// -----------------------------------------------------

#define WIFI_AP_IP IPAddress(192, 168, 4, 1)
#define WIFI_AP_GATEWAY IPAddress(192, 168, 4, 1)
#define WIFI_AP_SUBNET IPAddress(255, 255, 255, 0)

// -----------------------------------------------------
// Веб-сервер
// -----------------------------------------------------

constexpr uint16_t WEB_SERVER_PORT = 80;

#define WEB_ROOT_PATH "/"
#define WEB_STREAM_PATH "/stream"
#define WEB_STATUS_PATH "/api/status"
#define WEB_START_PATH "/api/start"
#define WEB_STOP_PATH "/api/stop"
#define WEB_FLASH_PATH "/api/flash"
#define WEB_SETTINGS_PATH "/api/settings"

// -----------------------------------------------------
// Камера OV2640 — распиновка AI Thinker ESP32-CAM
// -----------------------------------------------------

#define CAMERA_PIN_PWDN 32
#define CAMERA_PIN_RESET -1
#define CAMERA_PIN_XCLK 0
#define CAMERA_PIN_SIOD 26
#define CAMERA_PIN_SIOC 27

#define CAMERA_PIN_Y9 35
#define CAMERA_PIN_Y8 34
#define CAMERA_PIN_Y7 39
#define CAMERA_PIN_Y6 36
#define CAMERA_PIN_Y5 21
#define CAMERA_PIN_Y4 19
#define CAMERA_PIN_Y3 18
#define CAMERA_PIN_Y2 5

#define CAMERA_PIN_VSYNC 25
#define CAMERA_PIN_HREF 23
#define CAMERA_PIN_PCLK 22

// -----------------------------------------------------
// Вспышка
// GPIO4 — встроенный белый светодиод
// -----------------------------------------------------

constexpr uint8_t FLASH_LED_PIN = 4;
constexpr uint8_t FLASH_DEFAULT_BRIGHTNESS = 0;
constexpr uint8_t FLASH_MAX_BRIGHTNESS = 50;

// -----------------------------------------------------
// Параметры изображения
// -----------------------------------------------------

constexpr uint8_t CAMERA_DEFAULT_QUALITY = 12;
constexpr uint8_t CAMERA_MIN_QUALITY = 4;
constexpr uint8_t CAMERA_MAX_QUALITY = 63;

constexpr uint32_t TELEGRAM_POLL_INTERVAL_MS = 1500;
constexpr uint32_t TELEGRAM_RECONNECT_INTERVAL_MS = 10000;

// -----------------------------------------------------
// LittleFS
// -----------------------------------------------------

#define FILESYSTEM_FORMAT_ON_FAIL false

#define FILESYSTEM_INDEX_FILE "/index.html"

// -----------------------------------------------------
// Сетевые таймауты
// -----------------------------------------------------

constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 20000;
constexpr uint32_t WIFI_RECONNECT_INTERVAL_MS = 10000;
