#pragma once

#include <stdint.h>

// Почему камера выключена. Страница восстанавливает поток только после
// сбоя (простой, потеря Wi-Fi), но не после намеренной остановки.
enum class StreamStopReason : uint8_t
{
    None,
    Manual,
    Idle,
    WifiLost
};

// Ручная остановка запоминается всегда. Автоматическая - только если камера
// действительно работала, чтобы не затереть более раннюю ручную остановку.
inline StreamStopReason nextStopReason(
    StreamStopReason current,
    StreamStopReason requested,
    bool wasStreaming)
{
    if (requested == StreamStopReason::Manual || wasStreaming)
    {
        return requested;
    }

    return current;
}

inline const char *stopReasonName(StreamStopReason reason)
{
    switch (reason)
    {
    case StreamStopReason::Manual:
        return "manual";
    case StreamStopReason::Idle:
        return "idle";
    case StreamStopReason::WifiLost:
        return "wifi";
    default:
        return "none";
    }
}
