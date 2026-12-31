// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#pragma once

#include <cstddef>
#include <string>

namespace ewifi
{
    /// The longest name every router and the core's DHCP client take.
    inline constexpr size_t kMaxHostname = 32;

    /* @brief A display name as a network hostname: lower case letters, digits
    * and single dashes, at most kMaxHostname. Empty when nothing survives.
    *
    *     hostnameFrom("Studio Strings");    // "studio-strings"
    */
    inline std::string hostnameFrom(const std::string& displayName)
    {
        std::string out;
        for (char c : displayName)
        {
            if (c >= 'A' && c <= 'Z')
            {
                c = static_cast<char>(c - 'A' + 'a');
            }
            const bool bKeep = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
            if (bKeep)
            {
                out += c;
            }
            else if (!out.empty() && out.back() != '-')
            {
                out += '-';
            }
            if (out.size() == kMaxHostname)
            {
                break;
            }
        }
        while (!out.empty() && out.back() == '-')
        {
            out.pop_back();
        }
        return out;
    }
}
