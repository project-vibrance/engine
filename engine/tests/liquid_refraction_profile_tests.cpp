// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/graphics/liquid_glass_profile.h>
#include <array>
#include <iostream>

int main()
{
    bool passed = true;
    const auto expect = [&](bool condition, const char* message) {
        if (!condition) { std::cerr << message << '\n'; passed = false; }
    };
    const auto sample = [](float x, float y, float width, float height, float distance,
        float nx, float ny, float strength) {
        std::array<float, 2> result;
        vibrance::glass::glass_lens_offset(distance, vibrance::glass::edge_thickness(width, height),
            strength, nx, ny, x, y, width, height, result[0], result[1]);
        return result;
    };
    for (const float radius : { 0.0f, 1.0f, 6.0f, 18.0f, 40.0f })
    {
        const float face = vibrance::glass::glass_rim_diffusion(radius, 0.0f);
        const float rim = vibrance::glass::glass_rim_diffusion(radius, 1.0f);
        expect(radius == 0.0f ? face == 0.0f && rim == 0.0f : rim < face * 0.25f,
            "The lens must retain detail at the rim and preserve zero blur across the entire surface");
    }
    constexpr std::array<std::array<float, 4>, 3> earlierLens {{ { 470, 258, 8.0f, 42.0f },
        { 300, 54, 13.8f, 33.0f }, { 200, 40, 10.2f, 24.4f } }};
    for (const auto& [width, height, edge, depth] : earlierLens)
    {
        const auto lens = vibrance::glass::legacy_native_lens(width, height, 0.70f, 0.0f, 1.0f);
        expect(std::abs(lens.edge - edge) < 0.3f && std::abs(lens.depth - depth) < 0.3f,
            "Earlier services must receive the closest fit to the measured lens");
    }
    constexpr std::array<std::array<float, 2>, 8> panelBlur {{ { 48.0f, 0.345f }, { 64.0f, 0.345f }, { 80.0f, 0.405f },
        { 90.0f, 0.436f }, { 100.0f, 0.517f }, { 120.0f, 0.68f }, { 130.0f, 0.74f }, { 300.0f, 0.89f } }};
    for (const auto& [shortSide, frost] : panelBlur)
        for (const float scale : { 1.0f, 2.0f })
            expect(std::abs(vibrance::glass::glass_panel_diffusion(11.62f, 0.0f, shortSide * scale, scale) - frost) < 0.04f &&
                vibrance::glass::glass_panel_diffusion(0.0f, 0.0f, shortSide * scale, scale) == 0.0f,
                "Regular glass must frost with panel size as measured while clear glass stays sharp");
    constexpr std::array<std::array<float, 3>, 6> panelTone {{ { 0, 32, 32 }, { 64, 89, 82 }, { 128, 134, 122 },
        { 160, 152, 135 }, { 192, 166, 143 }, { 255, 185, 146 } }};
    for (const auto& [source, control, large] : panelTone)
        expect(std::abs(vibrance::glass::glass_regular_tone(source / 255.0f, 0.0f) * 255.0f - control) < 1.5f &&
            std::abs(vibrance::glass::glass_regular_tone(source / 255.0f, 1.0f) * 255.0f - large) < 1.5f,
            "Regular glass tone must match the measured control and panel curves");
    expect(vibrance::glass::glass_panel_tone(64.0f, 1.0f) < 0.05f && vibrance::glass::glass_panel_tone(220.0f, 2.0f) == 1.0f,
        "Panel tone must begin above control size and follow the display scale");
    for (const float size : { 12.0f, 24.0f, 48.0f, 80.0f, 160.0f, 300.0f, 640.0f })
    for (const float aspect : { 1.0f, 2.0f, 4.0f })
    for (const float strength : { 0.0f, 8.0f, 56.0f, 112.0f, 176.0f })
    for (unsigned step = 0; step <= 100; ++step)
    {
        const float edge = vibrance::glass::edge_thickness(size * aspect, size);
        const float distance = step == 100u ? -edge * 4.0f : -edge * 4.0f * step / 100.0f;
        const auto offset = sample(size * aspect * 0.9f, size + distance,
            size * aspect, size, distance, 0.6f, 0.8f, strength);
        expect(std::isfinite(offset[0]) && std::isfinite(offset[1]) &&
            std::hypot(offset[0], offset[1]) <= strength + 0.001f,
            "Every refracted ray must remain finite and inside its reserved source halo");
        if (step == 100 || strength == 0.0f)
            expect(offset[0] == 0.0f && offset[1] == 0.0f,
                "The inner face and zero-refraction endpoint must retain identity sampling");
    }
    const auto left = sample(160, 290, 640, 300, -10, 0, 1, 56);
    const auto right = sample(480, 290, 640, 300, -10, 0, 1, 56);
    const auto middle = sample(320, 290, 640, 300, -10, 0, 1, 56);
    expect(left[0] == 0.0f && right[0] == 0.0f && left[1] < -0.5f &&
        std::abs(left[1] - right[1]) < 0.001f && std::abs(left[1] - middle[1]) < 0.001f,
        "A flat edge must bend straight inwards by the same depth along its length");
    const auto top = sample(160, 10, 640, 300, -10, 0, -1, 56);
    expect(std::abs(top[0] - left[0]) < 0.001f && std::abs(top[1] + left[1]) < 0.001f,
        "Top and bottom optical surfaces must preserve reflection symmetry");
    const auto thumb = sample(8, 22, 64, 24, -2, 0, 1, 12);
    expect(thumb[0] == 0.0f && thumb[1] < 0.0f &&
        std::abs(vibrance::glass::edge_thickness(64, 24) - 24.0f * 0.36f) < 0.001f,
        "Small capsules must share the measured capsule lens proportions");
    struct Capture { float width, height, edge, depth, regularEdge, regularDepth; };
    constexpr std::array<Capture, 9> captures {{ { 90, 20, 7.2f, 13.0f, 5.0f, 10.0f }, { 62, 32, 11.5f, 20.8f, 8.0f, 16.0f },
        { 300, 54, 19.4f, 35.1f, 13.5f, 27.0f }, { 420, 64, 20.0f, 41.6f, 16.0f, 32.0f },
        { 200, 80, 20.0f, 52.0f, 20.0f, 40.0f }, { 200, 90, 20.0f, 58.5f, 20.0f, 45.0f },
        { 200, 110, 20.0f, 60.0f, 20.0f, 55.0f }, { 470, 258, 20.0f, 60.0f, 20.0f, 60.0f },
        { 700, 400, 20.0f, 60.0f, 20.0f, 60.0f } }};
    const float regularBlur = vibrance::glass::blur_radius(0.15f);
    for (const float scale : { 1.0f, 1.5f, 2.0f })
    for (const auto& capture : captures)
    for (const bool upright : { false, true })
    {
        const float width = (upright ? capture.height : capture.width) * scale;
        const float height = (upright ? capture.width : capture.height) * scale;
        const auto clear = vibrance::glass::native_lens(width, height, 0.7f, 0.0f, scale);
        const auto regular = vibrance::glass::native_lens(width, height, 0.7f, regularBlur, scale);
        expect(std::abs(clear.edge - capture.edge * scale) < 0.15f * scale &&
            std::abs(clear.depth - capture.depth * scale) < 0.15f * scale,
            "Clear glass must reproduce the lens measured from macOS at every size");
        expect(std::abs(regular.edge - capture.regularEdge * scale) < 0.15f * scale &&
            std::abs(regular.depth - capture.regularDepth * scale) < 0.15f * scale,
            "Regular glass must reproduce the lens measured from macOS at every size");
    }
    constexpr std::array<std::array<float, 2>, 12> island {{ { 0.75f, 43.6f }, { 1.25f, 39.1f }, { 1.75f, 35.5f },
        { 2.75f, 29.6f }, { 3.75f, 25.0f }, { 4.75f, 21.2f }, { 6.75f, 15.0f }, { 8.75f, 10.4f },
        { 10.75f, 6.8f }, { 12.75f, 4.1f }, { 14.75f, 2.1f }, { 16.75f, 0.8f } }};
    const auto islandLens = vibrance::glass::native_lens(470, 258, 0.7f, 0.0f, 1.0f);
    for (const auto& [depth, displacement] : island)
    {
        float x, y;
        vibrance::glass::glass_lens_offset(-depth, islandLens.edge, islandLens.depth, 0, -1, 235, depth, 470, 258, x, y);
        expect(x == 0.0f && std::abs(y - displacement) < 0.15f,
            "The island must bend its backdrop by the distances measured from macOS");
    }
    constexpr std::array<std::array<float, 3>, 8> turns {{ { 82, 82, 19.3f }, { 82, 90, 15.9f }, { 82, 100, 11.6f },
        { 82, 110, 7.0f }, { 82, 126, 0.0f }, { 40, 40, 19.6f }, { 40, 50, 10.4f }, { 40, 70, 0.0f } }};
    for (const auto& [radius, along, degrees] : turns)
    {
        float x, y;
        vibrance::glass::glass_corner_normal(2.25f, along, 700, 400, radius, -1, 0, x, y);
        expect(x < 0.0f && std::abs(std::atan2(-y, -x) * 57.2957795f - degrees) < 0.6f,
            "The bend must turn through a continuous corner at the measured angle");
    }
    float capsuleX, capsuleY;
    vibrance::glass::glass_corner_normal(27 - 20 * 0.6f, 27 - 20 * 0.8f, 300, 54, 27, 0, 0, capsuleX, capsuleY);
    expect(std::abs(capsuleX + 0.6f) < 0.001f && std::abs(capsuleY + 0.8f) < 0.001f,
        "A capsule must bend straight towards its centre of curvature");
    vibrance::glass::glass_corner_normal(2, 8, 520, 200, 0, -1, 0, capsuleX, capsuleY);
    expect(capsuleX == -1.0f && capsuleY == 0.0f, "Square corners must keep the contour's own normal");
    for (const float scale : { 1.0f, 2.0f })
    {
        const auto level = [&](float depth, float nx, float ny) {
            float highlight, shade;
            vibrance::glass::glass_rim_response(-depth * scale, scale, nx, ny, 0.60f, 1.0f, false, highlight, shade);
            return std::array { highlight, shade };
        };
        const float peak = level(0.25f, 0, -1)[0];
        expect(std::abs(peak - 1.0f) < 0.02f && std::abs(level(0.75f, 0, -1)[0] / peak - 0.573f) < 0.02f &&
            level(8.0f, 0, -1)[0] == 0.0f && level(0.25f, -1, 0)[0] == 0.0f && level(0.25f, 0, -1)[1] == 0.0f &&
            level(0.25f, 0, 1)[0] == peak && level(0.25f, -1, 0)[1] > 0.2f,
            "The rim must light the top and bottom alike, fade within eight points and darken the sides");
    }
    for (const float height : { 24.0f, 54.0f, 120.0f, 258.0f, 520.0f })
    {
        float previous = -1.0f;
        for (unsigned step = 0; step <= 100; ++step)
        {
            const float depth = vibrance::glass::native_lens(470, height, step / 100.0f, 0.0f, 1.0f).depth;
            expect(depth > previous && (step != 0 || depth == 0.0f), "The refraction setting must scale the lens from zero");
            previous = depth;
        }
    }
    return passed ? 0 : 1;
}
