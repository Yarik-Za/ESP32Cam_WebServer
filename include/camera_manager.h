#pragma once

#include <stdint.h>
#include "esp_camera.h"
#include "stop_reason.h"

class CameraManager
{
public:
    bool begin();
    bool isReady() const;

    void startStream();
    void stopStream(StreamStopReason reason = StreamStopReason::Manual);
    bool isStreaming() const;
    StreamStopReason getStopReason() const;

    camera_fb_t *getFrame();
    void returnFrame(camera_fb_t *frame);

    bool setFlash(uint8_t brightness);
    uint8_t getFlash() const;

    bool setFrameSize(framesize_t frameSize);
    framesize_t getFrameSize() const;

    bool setQuality(uint8_t quality);
    uint8_t getQuality() const;

    bool setHorizontalMirror(bool enabled);
    bool getHorizontalMirror() const;

    bool setVerticalFlip(bool enabled);
    bool getVerticalFlip() const;

private:
    bool _available = false;
    bool _initialized = false;
    bool _streaming = false;
    StreamStopReason _stopReason = StreamStopReason::None;
    bool _flashPwmAttached = false;

    uint8_t _flashBrightness = 0;
    uint8_t _quality = 12;

    framesize_t _frameSize = FRAMESIZE_VGA;

    bool _horizontalMirror = false;
    bool _verticalFlip = false;

    bool initializeCamera();
    void deinitializeCamera();

    camera_config_t createCameraConfig();
};

extern CameraManager cameraManager;