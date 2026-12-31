// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#include "eclipse_test.h"

#include <ewifi/hostname.h>

using namespace ewifi;

TEST(hostname_from_a_display_name)
{
    CHECK(hostnameFrom("Studio Strings") == "studio-strings");
    CHECK(hostnameFrom("  Jake's  Desk_2! ") == "jake-s-desk-2");
    CHECK(hostnameFrom("") == "");
    CHECK(hostnameFrom("!!!") == "");
}

TEST(hostname_is_cut_to_length_without_a_trailing_dash)
{
    CHECK(hostnameFrom(std::string(40, 'a')) == std::string(kMaxHostname, 'a'));
    CHECK(hostnameFrom(std::string(kMaxHostname - 1, 'a') + " b") == std::string(kMaxHostname - 1, 'a'));
}
