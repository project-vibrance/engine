// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>

namespace vibrance::win32::liquid_startup
{
struct SessionRecovery
{
    static constexpr std::array<std::uint64_t, 3> delays { 1000, 5000, 30000 };
    unsigned failures = 0;
    std::uint64_t retryAt = 0;
    bool blocked = false;

    bool can_start(std::uint64_t now) const noexcept { return !blocked && now >= retryAt; }

    void fail(std::uint64_t now, bool permanent) noexcept
    {
        if (permanent || failures == delays.size()) blocked = true;
        else retryAt = now + delays[failures++];
    }
};
}
