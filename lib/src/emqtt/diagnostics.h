// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace emqtt
{
    /* @brief How a device is doing, for HA's Diagnostic section.
    *
    * HomeAssistantDiscovery::publishDiagnosticSensor() advertises one sensor a
    * field; publish toJson() to HomeAssistantDiscovery::diagnosticsTopic().
    */
    struct DeviceDiagnostics
    {
        std::string ip;
        int32_t rssi{0};            ///< dBm
        uint32_t uptimeSeconds{0};
        std::string resetReason;    ///< why this boot happened
        uint32_t mqttSessions{0};   ///< broker connections since boot
        uint32_t freeHeap{0};       ///< bytes

        std::string toJson() const;
    };

    /// The end of a log as {"last":"...","lines":[...]}, whole lines only,
    /// newest last. `maxBytes` bounds the JSON; "last" fits an HA state.
    std::string logTailJson(const std::string& log, size_t maxBytes);
}
