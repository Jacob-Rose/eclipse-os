// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#include "diagnostics.h"

#include <algorithm>
#include <vector>

using namespace emqtt;

namespace
{
    // HA refuses a state over 255 characters.
    constexpr size_t kMaxStateChars = 250;

    /// Quoted for JSON. Anything not printable ASCII becomes '?': the log lives
    /// in RAM that a brownout can scramble, and HA drops a payload it cannot parse.
    std::string quoted(const std::string& text)
    {
        std::string out = "\"";
        for (const char c : text)
        {
            if (c == '"' || c == '\\')
            {
                out += '\\';
                out += c;
            }
            else
            {
                out += (c >= 0x20 && c < 0x7F) ? c : '?';
            }
        }
        out += '"';
        return out;
    }
}

std::string DeviceDiagnostics::toJson() const
{
    return "{\"ip\":" + quoted(ip) +
           ",\"rssi\":" + std::to_string(rssi) +
           ",\"uptime\":" + std::to_string(uptimeSeconds) +
           ",\"reset_reason\":" + quoted(resetReason) +
           ",\"mqtt_sessions\":" + std::to_string(mqttSessions) +
           ",\"free_heap\":" + std::to_string(freeHeap) + "}";
}

std::string emqtt::logTailJson(const std::string& log, size_t maxBytes)
{
    std::vector<std::string> lines;     // newest first
    std::string last = quoted("");
    size_t bytes = 0;
    size_t end = log.size();
    while (end > 0)
    {
        const size_t newline = log.rfind('\n', end - 1);
        const size_t start = newline == std::string::npos ? 0 : newline + 1;
        std::string text = log.substr(start, end - start);
        end = newline == std::string::npos ? 0 : newline;
        if (!text.empty() && text.back() == '\r')
        {
            text.pop_back();
        }
        if (text.empty())
        {
            continue;
        }

        if (bytes == 0)
        {
            last = quoted(text.substr(0, kMaxStateChars));
            bytes = std::string("{\"last\":,\"lines\":[]}").size() + last.size();
        }
        std::string line = quoted(text);
        if (bytes + line.size() + 1 > maxBytes)
        {
            break;
        }
        bytes += line.size() + 1;
        lines.push_back(std::move(line));
    }

    std::string out = "{\"last\":" + last + ",\"lines\":[";
    for (size_t i = lines.size(); i > 0; --i)
    {
        out += lines[i - 1];
        if (i > 1)
        {
            out += ',';
        }
    }
    return out + "]}";
}
