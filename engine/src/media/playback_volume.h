// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "playback_quality_detection.h"
#include <cmath>
#include <optional>

namespace playback_volume
{
inline bool volume_label(std::wstring_view name)
{
    const auto label = media_quality_detection::normalise(name);
    return label == L"volume" || label == L"media volume" || label == L"playback volume" ||
        label == L"master volume" || label == L"audio volume" || label == L"adjust volume" ||
        label == L"volume slider" || label == L"volume control" || label.starts_with(L"volume:");
}

inline bool volume_identifier(std::wstring_view identifier)
{
    const auto separator = identifier.find_last_of(L".:/#");
    if (separator != identifier.npos) identifier.remove_prefix(separator + 1);
    auto name = media_quality_detection::normalise(identifier);
    std::erase_if(name, [](wchar_t character) {
        return character == L'-' || character == L'_' || character == L' ';
    });
    return name == L"volume" || name == L"volumeslider" || name == L"volumecontrol" ||
        name == L"volumebar" || name == L"volumelevel" || name == L"playbackvolume" ||
        name == L"mediavolume";
}

class PlayerVolume
{
public:
    void read(double minimum, double maximum, double value)
    {
        if (!std::isfinite(minimum) || !std::isfinite(maximum) ||
            minimum < 0.0 || maximum <= minimum || !(value >= minimum && value <= maximum))
            return;
        if (gain) ambiguous = true;
        if (ambiguous) gain.reset();
        else gain = static_cast<float>((value - minimum) / (maximum - minimum));
    }

    std::optional<float> value() const { return gain; }

private:
    bool ambiguous = false;
    std::optional<float> gain;
};
}
