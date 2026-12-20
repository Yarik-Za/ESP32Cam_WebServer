
#include <Arduino.h>

#include "camera_manager.h"
#include "config.h"

CameraManager cameraManager;

camera_config_t CameraManager::createCameraConfig()
{
    camera_config_t config = {};

    config.pin_pwdn = CAMERA_PIN_PWDN;
    config.pin_reset = CAMERA_PIN_RESET;
    config.pin_xclk = CAMERA_PIN_XCLK;
    config.pin_sccb_sda = CAMERA_PIN_SIOD;
    config.pin_sccb_scl = CAMERA_PIN_SIOC;

    config.pin_d7 = CAMERA_PIN_Y9;
    config.pin_d6 = CAMERA_PIN_Y8;
    config.pin_d5 = CAMERA_PIN_Y7;
    config.pin_d4 = CAMERA_PIN_Y6;
    config.pin_d3 = CAMERA_PIN_Y5;
    config.pin_d2 = CAMERA_PIN_Y4;
    config.pin_d1 = CAMERA_PIN_Y3;
    config.pin_d0 = CAMERA_PIN_Y2;

    config.pin_vsync = CAMERA_PIN_VSYNC;
    config.pin_href = CAMERA_PIN_HREF;
    config.pin_pclk = CAMERA_PIN_PCLK;

    config.xclk_freq_hz = 20000000;
    config.ledc_timer = LEDC_TIMER_0;
    config.ledc_channel = LEDC_CHANNEL_0;

    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size = _frameSize;
    config.jpeg_quality = _quality;

    config.fb_count = psramFound() ? 2 : 1;
    config.fb_location = psramFound()
                             ? CAMERA_FB_IN_PSRAM
                             : CAMERA_FB_IN_DRAM;

    config.grab_mode = CAMERA_GRAB_LATEST;

    return config;
}

bool CameraManager::begin()
{
    if (_initialized)
    {
        return true;
    }

    Serial.println("[CAMERA] Initializing OV2640...");

    pinMode(FLASH_LED_PIN, OUTPUT);
    digitalWrite(FLASH_LED_PIN, LOW);

    _flashBrightness = 0;
    _flashPwmAttached = false;
    _streaming = false;

    camera_config_t config = createCameraConfig();

    esp_err_t result = esp_camera_init(&config);

    if (result != ESP_OK)
    {
        Serial.printf(
            "[CAMERA] Initialization failed: 0x%x\n",
            result);

        _initialized = false;
        return false;
    }

    sensor_t *sensor = esp_camera_sensor_get();

    if (sensor != nullptr)
    {
        sensor->set_framesize(sensor, _frameSize);
        sensor->set_quality(sensor, _quality);
    }

    _initialized = true;
    _streaming = false;

    Serial.println("[CAMERA] OV2640 initialized successfully");

    Serial.printf(
        "[CAMERA] PSRAM: %s\n",
        psramFound() ? "available" : "not available");

    return true;
}

bool CameraManager::isReady() const
{
    return _initialized;
}

void CameraManager::startStream()
{
    if (!_initialized)
    {
        Serial.println("[CAMERA] Cannot start stream: camera is not initialized");
        return;
    }

    if (_streaming)
    {
        return;
    }

    _streaming = true;
    Serial.println("[CAMERA] Stream enabled");
}

void CameraManager::stopStream()
{
    if (!_streaming)
    {
        return;
    }

    _streaming = false;
    Serial.println("[CAMERA] Stream disabled");
}

bool CameraManager::isStreaming() const
{
    return _streaming && _initialized;
}

camera_fb_t *CameraManager::getFrame()
{
    if (!isStreaming())
    {
        return nullptr;
    }

    return esp_camera_fb_get();
}

void CameraManager::returnFrame(camera_fb_t *frame)
{
    if (frame != nullptr)
    {
        esp_camera_fb_return(frame);
    }
}

void CameraManager::setFlash(uint8_t brightness)
{
    if (brightness == 0)
    {
        if (_flashPwmAttached)
        {
            ledcWrite(FLASH_LED_PIN, 0);
            ledcDetach(FLASH_LED_PIN);
            _flashPwmAttached = false;
        }

        pinMode(FLASH_LED_PIN, OUTPUT);
        digitalWrite(FLASH_LED_PIN, LOW);

        _flashBrightness = 0;
        return;
    }

    if (!_flashPwmAttached)
    {
        // Channel 7 avoids the camera's LEDC channel 0.
        if (!ledcAttachChannel(FLASH_LED_PIN, 5000, 8, 7))
        {
            Serial.println("[CAMERA] Failed to attach flash PWM");
            return;
        }

        _flashPwmAttached = true;
    }

    if (!ledcWrite(FLASH_LED_PIN, brightness))
    {
        Serial.println("[CAMERA] Failed to set flash brightness");
        return;
    }

    _flashBrightness = brightness;
}

uint8_t CameraManager::getFlash() const
{
    return _flashBrightness;
}

bool CameraManager::setFrameSize(framesize_t frameSize)
{
    if (!_initialized)
    {
        _frameSize = frameSize;
        return true;
    }

    sensor_t *sensor = esp_camera_sensor_get();

    if (sensor == nullptr)
    {
        return false;
    }

    if (sensor->set_framesize(sensor, frameSize) != 0)
    {
        return false;
    }

    _frameSize = frameSize;
    return true;
}

framesize_t CameraManager::getFrameSize() const
{
    return _frameSize;
}

bool CameraManager::setQuality(uint8_t quality)
{
    if (quality < CAMERA_MIN_QUALITY ||
        quality > CAMERA_MAX_QUALITY)
    {
        return false;
    }

    if (_initialized)
    {
        sensor_t *sensor = esp_camera_sensor_get();

        if (sensor == nullptr)
        {
            return false;
        }

        if (sensor->set_quality(sensor, quality) != 0)
        {
            return false;
        }
    }

    _quality = quality;
    return true;
}

uint8_t CameraManager::getQuality() const
{
    return _quality;
}
