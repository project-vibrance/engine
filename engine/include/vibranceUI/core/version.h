// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace vibrance
{
enum class VersionSyntax { eValidatedMetadata, eLegacy };

namespace detail
{
struct Version
{
    std::array<std::string_view, 3> core { "0", "0", "0" };
    std::vector<std::string_view> prerelease;
};

inline bool fits_version_number(std::string_view value)
{
    std::uint64_t number;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
    return result.ec == std::errc {} && result.ptr == value.data() + value.size();
}

inline bool numeric_version_identifier(std::string_view value)
{
    return !value.empty() && std::ranges::all_of(value, [](char c) { return c >= '0' && c <= '9'; });
}

inline std::optional<Version> parse_version(std::string_view value, VersionSyntax syntax)
{
    const bool legacy = syntax == VersionSyntax::eLegacy;
    if (value.starts_with('v') || (legacy && value.starts_with('V'))) value.remove_prefix(1);

    const auto forEachIdentifier = [](std::string_view list, auto accept) {
        for (;;)
        {
            const auto split = list.find('.');
            const auto token = list.substr(0, split);
            if (token.empty() || !accept(token)) return false;
            if (split == list.npos) return true;
            list.remove_prefix(split + 1);
        }
    };
    const auto validIdentifier = [](std::string_view identifier) {
        return std::ranges::all_of(identifier, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
        });
    };
    const auto leadingZero = [](std::string_view numeric) {
        return numeric.size() > 1 && numeric.starts_with('0');
    };

    if (const auto plus = value.find('+'); plus != value.npos)
    {
        if (!legacy && !forEachIdentifier(value.substr(plus + 1), validIdentifier)) return {};
        value = value.substr(0, plus);
    }
    Version result;
    if (const auto dash = value.find('-'); dash != value.npos)
    {
        if (!forEachIdentifier(value.substr(dash + 1), [&](std::string_view token) {
                if (!validIdentifier(token) || (numeric_version_identifier(token) && leadingZero(token))) return false;
                result.prerelease.push_back(token);
                return true;
            })) return {};
        value = value.substr(0, dash);
    }
    std::size_t index = 0;
    if (!forEachIdentifier(value, [&](std::string_view token) {
            if (index == result.core.size() || !numeric_version_identifier(token) || leadingZero(token) ||
                (legacy && !fits_version_number(token))) return false;
            result.core[index++] = token;
            return true;
        })) return {};
    return result;
}

inline int compare_version_identifiers(std::string_view left, std::string_view right, bool leftNumeric, bool rightNumeric)
{
    if (leftNumeric != rightNumeric) return leftNumeric ? -1 : 1;
    if (leftNumeric && left.size() != right.size()) return left.size() < right.size() ? -1 : 1;
    return (left > right) - (left < right);
}
}

inline bool valid_version(std::string_view value, VersionSyntax syntax = VersionSyntax::eValidatedMetadata)
{
    return detail::parse_version(value, syntax).has_value();
}

inline std::optional<int> compare_versions(std::string_view left, std::string_view right,
    VersionSyntax syntax = VersionSyntax::eValidatedMetadata)
{
    const auto a = detail::parse_version(left, syntax);
    const auto b = detail::parse_version(right, syntax);
    if (!a || !b) return {};
    for (std::size_t index = 0; index < a->core.size(); ++index)
        if (const auto order = detail::compare_version_identifiers(a->core[index], b->core[index], true, true)) return order;
    if (a->prerelease.empty() != b->prerelease.empty()) return a->prerelease.empty() ? 1 : -1;
    const auto isNumber = syntax == VersionSyntax::eLegacy ? detail::fits_version_number : detail::numeric_version_identifier;
    for (std::size_t index = 0; index < std::min(a->prerelease.size(), b->prerelease.size()); ++index)
    {
        const auto x = a->prerelease[index];
        const auto y = b->prerelease[index];
        if (const auto order = detail::compare_version_identifiers(x, y, isNumber(x), isNumber(y))) return order;
    }
    return (a->prerelease.size() > b->prerelease.size()) - (a->prerelease.size() < b->prerelease.size());
}
}
