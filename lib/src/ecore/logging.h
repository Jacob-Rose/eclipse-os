// Copyright 2024 | Jake Rose 
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#pragma once

#include <string>

#include "core.h"

namespace ecore
{
    namespace log
    {
        enum class Verbosity // levels are self explanatory
        {
            VeryVerbose, 
            Verbose,
            Display,
            Warning,
            Error,
            Fatal,
        };

        // not static: defined in logging.cpp; a static declaration here gave
        // every other translation unit an internal function with no definition
        std::string getVerbosityString(Verbosity inVerbosity);
    
        enum class Category : uint64_t
        {
            None        = 0b00000000, // none flag
            OnTick      = 0b00000001, // logging flag for those activated on the tick function
            State       = 0b00000010, // state related logging
            IO          = 0b00000100, // IO related logging
            Relic       = 0b00001000, // part of the relic core
            Screen      = 0b00010000, // part of the screen core
            Library     = 0b00100000, // part of the core eclipse library
        };
    
        // the flags combine; != comes with the enum class for free
        using CategoryBits = std::underlying_type_t<Category>;

        constexpr Category operator|(Category lhs, Category rhs)
        {
            return static_cast<Category>(static_cast<CategoryBits>(lhs) | static_cast<CategoryBits>(rhs));
        }

        constexpr Category operator&(Category lhs, Category rhs)
        {
            return static_cast<Category>(static_cast<CategoryBits>(lhs) & static_cast<CategoryBits>(rhs));
        }

        constexpr Verbosity ProjectVerbosity = Verbosity::Display;
        constexpr Category ProjectHideCategories = (
            Category::None |
            Category::Library |
            Category::OnTick
        );
    
        void dbgLog(const char *msg, Verbosity InVerbosity = Verbosity::Display, Category InHideCategories = Category::None);
        void dbgLog(std::string msg, Verbosity InVerbosity = Verbosity::Display, Category InHideCategories = Category::None);

        /* @brief The persistent log: the warnings and errors dbgLog lets
        * through, plus logNote() lines, kept in a ring of RAM that a watchdog
        * or software reset does not clear (a power cut does). It records with
        * DEBUG_LOGGING_ENABLED off too, so a deploy build on a wall still
        * remembers why it went quiet.
        *
        *     log::beginPersistentLog();                 // first thing in setup()
        *     dbgLog("WiFi lost", Verbosity::Warning);   // kept as "123.456 W WiFi lost"
        *     logNote("WiFi connected");                 // kept as "123.456 N WiFi connected"
        *     log::dumpPersistentLog();                  // later, e.g. the "log" serial command
        *
        * Lines before beginPersistentLog() go to Serial only.
        */
        /// @return true if lines from before this boot survived.
        bool beginPersistentLog();

        /// A Display line the persistent log keeps too: the few routine events
        /// (a connect, a heartbeat) worth having beside the warnings.
        void logNote(const char* msg);

        /// Boots since the ring was last wiped by a power cut; 0 before beginPersistentLog().
        uint32_t persistentLogBoot();

        /// The ring, oldest line first.
        std::string persistentLog();

        /// Writes the ring to Serial between marker lines.
        void dumpPersistentLog();

        void clearPersistentLog();

        /* @brief A copy of the persistent log in the last 4KB of flash (the
        * core's EEPROM sector), for a board that is going to lose power before
        * anyone reads it. Flash wears and a write pauses the other core for
        * ~50ms, so this is for a board that has locked up, not for every
        * disconnect: a save is refused within minIntervalMs of the last one,
        * counting across reboots (a power cut resets the count).
        *
        *     log::tickPersistentLog();                               // every loop()
        *     log::savePersistentLogToFlash("watchdog reset", 12h);   // when it has gone wrong
        *     log::dumpFlashLog();                                    // the "log flash" command
        */
        /// @return true if it wrote.
        bool savePersistentLogToFlash(const char* reason, uint32_t minIntervalMs);

        /// Keeps the flash save's clock, which millis() alone loses at a reboot.
        void tickPersistentLog();

        /// Writes the flash copy, if there is one, to Serial.
        void dumpFlashLog();
    }
}