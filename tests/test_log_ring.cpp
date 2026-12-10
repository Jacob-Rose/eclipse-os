// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#include "eclipse_test.h"

#include <ecore/log_ring.h>
#include <ecore/logging.h>

#include <cstring>

using namespace ecore::log;

TEST(log_ring_keeps_order_before_and_after_wrapping)
{
    LogRing<8> ring{};
    ring.validate();
    ring.write("abc", 3);
    CHECK(ring.snapshot() == "abc");

    ring.write("defgh", 5);
    CHECK(ring.snapshot() == "abcdefgh");

    ring.write("ij", 2);
    CHECK(ring.snapshot() == "cdefghij");

    // longer than the ring: only the tail survives
    ring.write("0123456789", 10);
    CHECK(ring.snapshot() == "23456789");
}

TEST(log_ring_survives_a_reset_and_wipes_noise)
{
    LogRing<8> ring;
    std::memset(&ring, 0xA5, sizeof(ring));     // power-on RAM
    CHECK(!ring.validate());
    CHECK_EQ(ring.boot, 1u);
    CHECK(ring.snapshot().empty());

    ring.write("boot1", 5);
    CHECK(ring.validate());                     // a watchdog reboot
    CHECK_EQ(ring.boot, 2u);
    CHECK(ring.snapshot() == "boot1");

    ring.head = 99;                             // corrupt
    CHECK(!ring.validate());
    CHECK_EQ(ring.boot, 1u);
}

TEST(log_persistent_records_what_dbglog_lets_through)
{
    beginPersistentLog();
    clearPersistentLog();
    dbgLog("kept line", Verbosity::Warning);
    dbgLog("routine line", Verbosity::Display);
    logNote("a note");
    const std::string text = persistentLog();
    CHECK(text.find(" W kept line\n") != std::string::npos);
    CHECK(text.find(" N a note\n") != std::string::npos);
    CHECK(text.find("routine line") == std::string::npos);
}
