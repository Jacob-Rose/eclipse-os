// Copyright 2024 | Jake Rose 
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#include "logging.h"
#include "log_ring.h"

#include <string>
#include <ecore/core.h>

#include <cstring>
#include <memory>
#include <type_traits>

#if USE_ARDUINO
#include <pico/critical_section.h>
#include <hardware/flash.h>
#else
#include <mutex>
#endif

using namespace ecore::log;

std::string ecore::log::getVerbosityString(ecore::log::Verbosity inVerbosity)
{
    switch(inVerbosity)
    {
        case Verbosity::VeryVerbose: return "VeryVerbose";
        case Verbosity::Verbose:     return "Verbose";
        case Verbosity::Display:     return "Display";
        case Verbosity::Warning:     return "Warning";
        case Verbosity::Error:       return "Error";
        case Verbosity::Fatal:       return "Fatal";
        default:                     return "UnknownVerbosity";
    }

    return "";
}

std::string padString(std::string input, int length) {
    while (input.length() < length) {
        input += " ";  // Append spaces until desired length
    }
    return input.substr(0, length);  // Trim if too long
}

namespace
{
    constexpr size_t kPersistentLogBytes = 8192;
    using Ring = ecore::log::LogRing<kPersistentLogBytes>;

#if USE_ARDUINO
    // NOLOAD: the startup code neither zeroes nor copies it, so a watchdog
    // reboot finds the last boot's lines still here.
    Ring ring __attribute__((section(".uninitialized_data.eclipse_log")));
    critical_section_t ringLock;

    struct RingGuard
    {
        RingGuard()  { critical_section_enter_blocking(&ringLock); }
        ~RingGuard() { critical_section_exit(&ringLock); }
    };
#else
    Ring ring{};
    std::mutex ringMutex;

    struct RingGuard
    {
        std::lock_guard<std::mutex> lock{ringMutex};
    };
#endif

    bool bRingReady = false;

    // The ring keeps warnings and up, and logNote() lines.
    constexpr Verbosity kPersistentVerbosity = Verbosity::Warning;

    /// When the flash copy was last written, in uptime carried across reboots.
    struct FlashGate
    {
        static constexpr uint32_t kMagic = 0xF1A56A7Eu;
        uint32_t magic;
        uint32_t sinceSaveMs;   ///< Uptime since the last save, summed over reboots.
        uint32_t lastTick;      ///< millis() at the last tick, this boot.
        uint32_t saved;         ///< Nonzero once a save has happened since power on.
    };

    /// The flash copy's layout: this header, then the text.
    struct FlashLogHeader
    {
        static constexpr uint32_t kMagic = 0xEC1F1A54u;
        uint32_t magic;
        uint32_t boot;
        uint32_t length;
        char reason[52];
    };
    constexpr size_t kFlashSectorBytes = 4096;
    constexpr size_t kFlashTextBytes = kFlashSectorBytes - sizeof(FlashLogHeader);

#if USE_ARDUINO
    FlashGate gate __attribute__((section(".uninitialized_data.eclipse_log_gate")));
#else
    FlashGate gate{};
#endif

    char verbosityLetter(Verbosity v)
    {
        switch (v)
        {
            case Verbosity::VeryVerbose: return 'v';
            case Verbosity::Verbose:     return 'V';
            case Verbosity::Display:     return 'D';
            case Verbosity::Warning:     return 'W';
            case Verbosity::Error:       return 'E';
            case Verbosity::Fatal:       return 'F';
        }
        return '?';
    }

    void recordLine(const char* msg, char letter)
    {
        if (!bRingReady)
        {
            return;
        }

        const uint32_t now = millis();
        char prefix[24];
        const int prefixLength = snprintf(prefix, sizeof(prefix), "%lu.%03lu %c ",
                                          static_cast<unsigned long>(now / 1000),
                                          static_cast<unsigned long>(now % 1000),
                                          letter);

        RingGuard guard;
        ring.write(prefix, static_cast<size_t>(prefixLength));
        ring.write(msg, strlen(msg));
        ring.write("\n", 1);
    }
}

bool ecore::log::beginPersistentLog()
{
#if USE_ARDUINO
    critical_section_init(&ringLock);
#endif
    const bool kept = ring.validate();
    if (gate.magic != FlashGate::kMagic)
    {
        gate = FlashGate{FlashGate::kMagic, 0, 0, 0};
    }
    gate.lastTick = 0;  // millis() starts again at this boot
    bRingReady = true;
    return kept;
}

void ecore::log::logNote(const char* msg)
{
    recordLine(msg, 'N');
#if DEBUG_LOGGING_ENABLED
    Serial.print(padString(getVerbosityString(Verbosity::Display), 15).c_str());
    Serial.print(" | ");
    Serial.println(msg);
#endif
}

void ecore::log::tickPersistentLog()
{
    const uint32_t now = millis();
    gate.sinceSaveMs += now - gate.lastTick;
    gate.lastTick = now;
}

#if USE_ARDUINO
extern "C" uint8_t _EEPROM_start;

bool ecore::log::savePersistentLogToFlash(const char* reason, uint32_t minIntervalMs)
{
    if (!bRingReady)
    {
        return false;
    }
    tickPersistentLog();
    if (gate.saved && gate.sinceSaveMs < minIntervalMs)
    {
        dbgLog("Flash log save skipped: too soon after the last", Verbosity::Warning);
        return false;
    }

    // The newest lines that fit, cut at a line start.
    std::string text = persistentLog();
    if (text.size() > kFlashTextBytes)
    {
        size_t from = text.size() - kFlashTextBytes;
        const size_t lineStart = text.find('\n', from);
        from = lineStart == std::string::npos ? from : lineStart + 1;
        text.erase(0, from);
    }

    // Built on the heap: flash takes whole 256-byte pages, and this is too
    // big for the network core's stack.
    std::unique_ptr<uint8_t[]> sector(new uint8_t[kFlashSectorBytes]);
    std::memset(sector.get(), 0xFF, kFlashSectorBytes);
    FlashLogHeader header{FlashLogHeader::kMagic, ring.boot, static_cast<uint32_t>(text.size()), {}};
    snprintf(header.reason, sizeof(header.reason), "%s", reason);
    std::memcpy(sector.get(), &header, sizeof(header));
    std::memcpy(sector.get() + sizeof(header), text.data(), text.size());

    const uint32_t offset = reinterpret_cast<uintptr_t>(&_EEPROM_start) - XIP_BASE;
    noInterrupts();
    rp2040.idleOtherCore();
    flash_range_erase(offset, kFlashSectorBytes);
    flash_range_program(offset, sector.get(), kFlashSectorBytes);
    rp2040.resumeOtherCore();
    interrupts();

    gate.saved = 1;
    gate.sinceSaveMs = 0;

    char msg[96];
    snprintf(msg, sizeof(msg), "Persistent log saved to flash (%u bytes): %s", static_cast<unsigned>(text.size()), reason);
    dbgLog(msg, Verbosity::Warning);
    return true;
}

void ecore::log::dumpFlashLog()
{
    // Flash is memory-mapped: read it in place.
    const auto* header = reinterpret_cast<const FlashLogHeader*>(&_EEPROM_start);
    if (header->magic != FlashLogHeader::kMagic || header->length > kFlashTextBytes)
    {
        Serial.println("----- no log saved in flash -----");
        return;
    }
    char title[96];
    snprintf(title, sizeof(title), "----- flash log, boot %lu: %.*s -----",
             static_cast<unsigned long>(header->boot), static_cast<int>(sizeof(header->reason)), header->reason);
    Serial.println(title);
    const std::string text(reinterpret_cast<const char*>(header + 1), header->length);
    Serial.print(text.c_str());
    Serial.println("----- end of flash log -----");
}
#else
bool ecore::log::savePersistentLogToFlash(const char* reason, uint32_t minIntervalMs)
{
    (void)reason;
    (void)minIntervalMs;
    return false;
}

void ecore::log::dumpFlashLog()
{
    Serial.println("----- no flash log on the host -----");
}
#endif

uint32_t ecore::log::persistentLogBoot()
{
    return bRingReady ? ring.boot : 0;
}

std::string ecore::log::persistentLog()
{
    if (!bRingReady)
    {
        return {};
    }
    RingGuard guard;
    return ring.snapshot();
}

void ecore::log::dumpPersistentLog()
{
    // Copied out first: Serial can block on a slow host, and the other core
    // must not wait on that to log.
    const std::string text = persistentLog();
    Serial.println("----- persistent log -----");
    Serial.print(text.c_str());
    Serial.println("----- end of log -----");
}

void ecore::log::clearPersistentLog()
{
    if (!bRingReady)
    {
        return;
    }
    RingGuard guard;
    ring.clear();
}

void ecore::log::dbgLog(const char *InMsg, Verbosity InVerbosity, Category InHideCategories)
{
    if(ProjectVerbosity > InVerbosity)
    {
        return;
    }

    if((ProjectHideCategories & InHideCategories) != Category::None)
    {
        return;
    }

    if (InVerbosity >= kPersistentVerbosity)
    {
        recordLine(InMsg, verbosityLetter(InVerbosity));
    }

#if DEBUG_LOGGING_ENABLED
    std::string verbosityMsg = padString(getVerbosityString(InVerbosity).c_str(), 15);
    Serial.print(verbosityMsg.c_str());
    Serial.print(" | ");
    Serial.println(InMsg);
#endif
}

void ecore::log::dbgLog(std::string msg, Verbosity InVerbosity, Category InHideCategories)
{ 
    dbgLog(msg.c_str(), InVerbosity, InHideCategories);
}
