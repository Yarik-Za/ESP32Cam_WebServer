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

    const bool hasPsram = psramFound();
    config.jpeg_buffer_size = hasPsram ? 512 * 1024 : 0;

    config.fb_count = hasPsram ? 2 : 1;
    config.fb_location = hasPsram
                             ? CAMERA_FB_IN_PSRAM
                             : CAMERA_FB_IN_DRAM;
    config.grab_mode = CAMERA_GRAB_LATEST;

    return config;
}

bool CameraManager::begin()
{
    if (_available)
    {
        return true;
    }

    Serial.println("[CAMERA] Preparing camera manager...");

    pinMode(FLASH_LED_PIN, OUTPUT);
    digitalWrite(FLASH_LED_PIN, LOW);

    _flashBrightness = 0;
    _flashPwmAttached = false;
    _streaming = false;
    _initialized = false;

    _available = true;

    Serial.println("[CAMERA] Manager ready. Sensor initialization deferred.");
    Serial.printf("[CAMERA] PSRAM: %s\n", psramFound() ? "available" : "not available");

    return true;
}

bool CameraManager::initializeCamera()
{
    if (_initialized)
    {
        return true;
    }

    Serial.println("[CAMERA] Initializing OV2640...");

    camera_config_t config = createCameraConfig();
    const esp_err_t result = esp_camera_init(&config);

    if (result != ESP_OK)
    {
        Serial.printf("[CAMERA] Initialization failed: 0x%x\n", result);
        return false;
    }

    sensor_t *sensor = esp_camera_sensor_get();

    if (sensor == nullptr)
    {
        Serial.println("[CAMERA] Sensor handle is unavailable.");
        esp_camera_deinit();
        return false;
    }

    if (sensor->set_framesize(sensor, _frameSize) != 0 ||
        sensor->set_quality(sensor, _quality) != 0 ||
        sensor->set_hmirror(sensor, _horizontalMirror ? 1 : 0) != 0 ||
        sensor->set_vflip(sensor, _verticalFlip ? 1 : 0) != 0)
    {

        Serial.println("[CAMERA] Failed to apply camera settings.");
        esp_camera_deinit();
        return false;
    }

    _initialized = true;

    Serial.println("[CAMERA] OV2640 initialized successfully");

    return true;
}

void CameraManager::deinitializeCamera()
{
    if (!_initialized)
    {
        return;
    }

    Serial.println("[CAMERA] Deinitializing OV2640...");

    const esp_err_t result = esp_camera_deinit();

    if (result == ESP_OK)
    {
        _initialized = false;
        Serial.println("[CAMERA] OV2640 deinitialized.");
    }
    else
    {
        Serial.printf("[CAMERA] Deinitialization failed: 0x%x\n", result);
    }
}

bool CameraManager::isReady() const
{
    return _available;
}

void CameraManager::startStream()
{
    if (!_available)
    {
        Serial.println("[CAMERA] Cannot start stream: manager is unavailable");
        return;
    }

    if (_streaming)
    {
        return;
    }

    if (!initializeCamera())
    {
        Serial.println("[CAMERA] Stream start failed.");
        return;
    }

    _streaming = true;
    _stopReason = StreamStopReason::None;

    Serial.println("[CAMERA] Stream enabled");
}

void CameraManager::stopStream(StreamStopReason reason)
{
    _stopReason = nextStopReason(_stopReason, reason, _streaming);
    _streaming = false;

    deinitializeCamera();

    Serial.println("[CAMERA] Stream disabled");
}

StreamStopReason CameraManager::getStopReason() const
{
    return _stopReason;
}

bool CameraManager::isStreaming() const
{
    return _streaming && _initialized;
}

camera_fb_t *CameraManager::getFrame()
{
    if (!isStreaming()) {
        return nullptr;
    }

    return esp_camera_fb_get();
}

void CameraManager::returnFrame(camera_fb_t *frame)
{
    if (frame != nullptr) {
        esp_camera_fb_return(frame);
    }
}

bool CameraManager::setFlash(uint8_t brightness)
{
    brightness = min(brightness, FLASH_MAX_BRIGHTNESS);
    if (brightness == 0) {
        if (_flashPwmAttached) {
            const bool dutyCleared = ledcWrite(FLASH_LED_PIN, 0);
            const bool detached = ledcDetach(FLASH_LED_PIN);

            if (detached) {
                _flashPwmAttached = false;
                pinMode(FLASH_LED_PIN, OUTPUT);
                digitalWrite(FLASH_LED_PIN, LOW);
            }

            _flashBrightness = 0;

            if (!dutyCleared && !detached) {
                Serial.println("[CAMERA] Failed to switch flash off");
                return false;
            }

            return true;
        }

        pinMode(FLASH_LED_PIN, OUTPUT);
        digitalWrite(FLASH_LED_PIN, LOW);
        _flashBrightness = 0;
        return true;
    }

    if (!_flashPwmAttached) {
        // LEDC channel 7 is separate from the camera XCLK channel 0.
        if (!ledcAttachChannel(FLASH_LED_PIN, 5000, 8, 7)) {
            Serial.println("[CAMERA] Failed to attach flash PWM");
            pinMode(FLASH_LED_PIN, OUTPUT);
            digitalWrite(FLASH_LED_PIN, LOW);
            return false;
        }

        _flashPwmAttached = true;
    }

    if (!ledcWrite(FLASH_LED_PIN, brightness)) {
        Serial.println("[CAMERA] Failed to set flash brightness");

        if (ledcWrite(FLASH_LED_PIN, 0)) {
            _flashBrightness = 0;
        } else if (ledcDetach(FLASH_LED_PIN)) {
            _flashPwmAttached = false;
            pinMode(FLASH_LED_PIN, OUTPUT);
            digitalWrite(FLASH_LED_PIN, LOW);
            _flashBrightness = 0;
        } else {
            Serial.println("[CAMERA] WARNING: Could not force flash output low");
        }

        return false;
    }

    _flashBrightness = brightness;
    return true;
}

uint8_t CameraManager::getFlash() const
{
    return _flashBrightness;
}

bool CameraManager::setFrameSize(framesize_t frameSize)
{
    if (frameSize < FRAMESIZE_QQVGA || frameSize > FRAMESIZE_UXGA) {
        return false;
    }

    if (!_initialized) {
        _frameSize = frameSize;
        return true;
    }

    sensor_t *sensor = esp_camera_sensor_get();

    if (sensor == nullptr) {
        return false;
    }

    if (sensor->set_framesize(sensor, frameSize) != 0) {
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
    if (quality < CAMERA_MIN_QUALITY || quality > CAMERA_MAX_QUALITY) {
        return false;
    }

    if (_initialized) {
        sensor_t *sensor = esp_camera_sensor_get();

        if (sensor == nullptr) {
            return false;
        }

        if (sensor->set_quality(sensor, quality) != 0) {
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

bool CameraManager::setHorizontalMirror(bool enabled)
{
    if (_initialized)
    {
        sensor_t *sensor = esp_camera_sensor_get();

        if (sensor == nullptr || sensor->set_hmirror(sensor, enabled ? 1 : 0) != 0)
        {
            return false;
        }
    }

    _horizontalMirror = enabled;
    return true;
}

bool CameraManager::getHorizontalMirror() const
{
    return _horizontalMirror;
}

bool CameraManager::setVerticalFlip(bool enabled)
{
    if (_initialized)
    {
        sensor_t *sensor = esp_camera_sensor_get();

        if (sensor == nullptr || sensor->set_vflip(sensor, enabled ? 1 : 0) != 0)
        {
            return false;
        }
    }

    _verticalFlip = enabled;
    return true;
}

bool CameraManager::getVerticalFlip() const
{
    return _verticalFlip;
}