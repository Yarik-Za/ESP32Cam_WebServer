#pragma once

#include <stdint.h>

class StreamState
{
public:
    StreamState()
        : _frameFailures(0),
          _idleTracking(false),
          _idleSince(0)
    {
    }
    void onClientConnected()
    {
        _frameFailures = 0;
        _idleTracking = false;
    }

    bool onFrameFailure(uint8_t maxFailures)
    {
        if (_frameFailures < maxFailures)
        {
            ++_frameFailures;
        }

        return _frameFailures >= maxFailures;
    }

    uint8_t frameFailures() const
    {
        return _frameFailures;
    }

    void onFrameSuccess()
    {
        _frameFailures = 0;
    }

    bool shouldStopIdleCamera(
        bool cameraStreaming,
        uint32_t now,
        uint32_t timeoutMs)
    {
        if (!cameraStreaming)
        {
            _idleTracking = false;
            return false;
        }

        if (!_idleTracking)
        {
            _idleTracking = true;
            _idleSince = now;
            return false;
        }

        return static_cast<uint32_t>(now - _idleSince) >= timeoutMs;
    }

private:
    uint8_t _frameFailures;
    bool _idleTracking;
    uint32_t _idleSince;
};