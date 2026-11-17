#pragma once

#define ADVENTUREXP_VERSION_MAJOR 4
#define ADVENTUREXP_VERSION_MINOR 2
#define ADVENTUREXP_VERSION_PATCH 13
#define ADVENTUREXP_VERSION_STRING "4.2.13"

namespace AdventureXP
{
    inline constexpr const char* kVersionString = ADVENTUREXP_VERSION_STRING;
    inline constexpr int kVersionMajor = ADVENTUREXP_VERSION_MAJOR;
    inline constexpr int kVersionMinor = ADVENTUREXP_VERSION_MINOR;
    inline constexpr int kVersionPatch = ADVENTUREXP_VERSION_PATCH;
}