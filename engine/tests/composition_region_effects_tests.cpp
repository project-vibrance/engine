// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "../src/platform/win32/composition_region_effects.h"
#include "../src/platform/win32/composition_raw_backdrop_clip.h"

#include <iostream>
#include <cmath>
#include <limits>

int main()
{
    using namespace vibrance::win32;
    bool passed = true;
    const auto check = [&](bool condition, const char* message) {
        if (!condition) { std::cerr << message << '\n'; passed = false; }
    };
    check(composition_supported_material_flags(2u, 0u) == 0u &&
        composition_supported_material_flags(0xAABBCC03u, 0u) == 0xAABBCC01u,
        "An older pinned renderer must retain its lens and upper cap without unsupported tint flags");
    check(composition_supported_material_flags(0xAABBCC03u, liquidDwmPreserveBackdropColour) == 0xAABBCC03u &&
        composition_supported_material_flags(0xAABBCC01u, 0u) == 0xAABBCC01u,
        "A capable renderer must receive the tint policy without changing existing material requests");
    check(liquid_glass_cap_fully_opaque(true, 1.0f, 1.0f) &&
        liquid_glass_cap_fully_opaque(true, 2.0f, 3.0f),
        "A painted cap is fully opaque when both gradient endpoints clamp to one");
    const float translucent = std::nextafter(1.0f, 0.0f);
    check(!liquid_glass_cap_fully_opaque(false, 1.0f, 1.0f) &&
        !liquid_glass_cap_fully_opaque(true, translucent, 1.0f) &&
        !liquid_glass_cap_fully_opaque(true, 1.0f, translucent) &&
        !liquid_glass_cap_fully_opaque(true, std::numeric_limits<float>::quiet_NaN(), 1.0f),
        "Absent or even slightly translucent cap paint must retain its optical material");
    check(composition_supported_material_flags(7u, liquidDwmPreserveBackdropColour) == 3u &&
        composition_supported_material_flags(5u, 0u) == 1u,
        "The content-cap flag must stay inside the application process");
    {
        VibranceCompositionRegion covered {};
        covered.width = 470.0f;
        covered.height = 260.0f;
        float rect[4] {}, fade[4] {};
        check(composition_hide_glass_under_content(covered, 0.0f, 0.0f, rect, fade) == 1.0f &&
            fade[3] == 0.0f, "Glass without solid content must keep its whole rim");
        covered.paintCapGradient = 4u;
        covered.capGradient[0] = covered.capGradient[1] = 1.0f;
        check(composition_hide_glass_under_content(covered, 0.0f, 12.0f, rect, fade) == 0.0f &&
            rect[0] == -12.0f && rect[2] == 494.0f && rect[3] > 0.0f && fade[3] == 1.0f,
            "A solid surface must hide every row of the glass behind it");
        check(rect[1] >= 32768.0f,
            "Hidden glass must stay hidden while the compositor still holds a taller surface");
        check(!composition_liquid_rim_clock_required(covered),
            "A hidden rim must not keep an animation clock running");
        covered.capGradient[1] = 0.0f;
        covered.capGradient[2] = 0.5f;
        covered.capGradient[3] = 1.0f;
        fade[3] = 0.0f;
        check(composition_hide_glass_under_content(covered, 0.0f, 0.0f, rect, fade) == 1.0f &&
            rect[1] == 130.0f && rect[3] == 130.0f && fade[0] > 16.0f && fade[0] < 32.0f &&
            fade[2] == 0.0f && fade[3] == 1.0f,
            "Glass must fade in below the solid part of a gradient");
        check(composition_liquid_rim_clock_required(covered), "A visible rim must keep its animation");
        float previous = fade[0];
        for (const float alpha : { 0.25f, 0.5f, 0.9f, 0.99f, 0.99999f })
        {
            covered.capGradient[1] = alpha;
            fade[3] = 0.0f;
            const float rim = composition_hide_glass_under_content(covered, 0.0f, 0.0f, rect, fade);
            check(std::abs(rim - (1.0f - alpha)) < 0.0001f,
                "The rim must fade with the glass it outlines");
            check(std::isfinite(fade[0]) && fade[0] > previous,
                "Glass must withdraw continuously as its surface becomes solid");
            previous = fade[0];
        }
        float scrollRect[4] { 0.0f, 20.0f, 470.0f, 100.0f }, scrollFade[4] { 8.0f, 8.0f, 0.0f, 1.0f };
        composition_hide_glass_under_content(covered, 0.0f, 0.0f, scrollRect, scrollFade);
        check(scrollRect[1] == 20.0f && scrollFade[0] == 8.0f,
            "A translucent surface must keep its scroll viewport");
        covered.capGradient[0] = 0.9f;
        fade[3] = 0.0f;
        composition_hide_glass_under_content(covered, 0.0f, 0.0f, rect, fade);
        check(fade[3] == 0.0f, "Tinted glass must not be mistaken for a solid surface");
    }
    VibranceCompositionRegion rawDependency {};
    rawDependency.paintCapGradient = 1u;
    rawDependency.capGradient[0] = rawDependency.capGradient[1] = 1.0f;
    check(!composition_raw_backdrop_required(rawDependency),
        "An opaque merging shell must not paint an unused desktop dependency around its silhouette");
    rawDependency.capGradient[1] = translucent;
    check(composition_raw_backdrop_required(rawDependency),
        "Even slight cap translucency must restore the lens's original backdrop dependency");
    rawDependency.paintCapGradient = 0u;
    rawDependency.capGradient[1] = 1.0f;
    check(composition_raw_backdrop_required(rawDependency),
        "Glass without cap paint must retain its backdrop dependency");


    for (float height : { 72.0f, 90.0f, 108.0f, 140.0f })
        for (unsigned layer : { 1u, 2u })
        {
            VibranceCompositionRegion backing {};
            backing.shape = 3u;
            backing.width = 376.0f - 20.0f * layer;
            backing.height = height;
            backing.cornerRadius = 24.0f - layer;
            backing.hasExclusion = 1u;
            backing.exclusion.shape = 3u;
            backing.exclusion.x = -10.0f;
            backing.exclusion.y = -7.0f;
            backing.exclusion.width = backing.width + 20.0f;
            backing.exclusion.height = height;
            backing.exclusion.cornerRadius = backing.cornerRadius + 1.0f;
            backing.viewportRect[1] = 12.0f;
            backing.viewportRect[3] = 640.0f;
            backing.viewportFade[0] = backing.viewportFade[1] = 16.0f;
            backing.viewportFade[3] = 1.0f;
            const auto source = composition_raw_backdrop_source_region(backing);
            check(source.hasExclusion == 0u && source.exclusion.width == 0.0f,
                "Stacked notification dependencies must retain source pixels behind the card in front");
            check(source.width == backing.width && source.height == backing.height &&
                source.shape == backing.shape && source.cornerRadius == backing.cornerRadius &&
                source.liquidRim == backing.liquidRim && source.opacity == backing.opacity &&
                source.viewportRect[1] == backing.viewportRect[1] &&
                source.viewportFade[3] == backing.viewportFade[3],
                "Full backing dependencies must retain their external silhouette, rim and scroll viewport");
            check(backing.hasExclusion == 1u && backing.exclusion.y == -7.0f,
                "Preparing a raw dependency must preserve the optical shader's original coverage cutout");
        }
    const auto detached = composition_bridge_clip_profiles(132.0f, 60.0f, 0.0f);
    const auto joined = composition_bridge_clip_profiles(132.0f, 60.0f, 1.0f);
    check(detached.size() == 2u && joined.size() == 1u,
        "A native bridge clip must retain a real gap when detached and join only as its optical neck joins");
    for (float amount : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        for (float width : { 30.0f, 60.0f, 100.0f, 132.0f, 180.0f })
            for (const auto& profile : composition_bridge_clip_profiles(width, 60.0f, amount))
                for (const auto& point : profile)
                {
                    const float distance = composition_bridge_clip_distance(
                        point[0], point[1], width, 60.0f, amount);
                    check(point[0] >= 0 && point[0] <= width && point[1] >= 0 && point[1] <= 30.0f,
                        "Bridge dependency contours must stay within the shader's dispatch bounds");
                    check(distance <= 0.002f &&
                        (std::abs(distance) < 0.002f || point[0] == 0 || point[0] == width),
                        "Bridge clip vertices must match the optical boundary rather than its rectangular halo");
                }
    VibranceCompositionRegion rim {};
    rim.liquidRim = 0.6f;
    rim.opacity = 1.0f;
    check(composition_liquid_rim_clock_required(rim),
        "A visible animated glass rim must retain its native clock");
    rim.paintCapGradient = 0xDDEEFF01u;
    rim.capGradient[0] = rim.capGradient[1] = 1.0f;
    check(!composition_liquid_rim_clock_required(rim),
        "Fully opaque cap paint must stop the invisible native rim clock");
    rim.opacity = 0.35f;
    check(!composition_liquid_rim_clock_required(rim),
        "Fading a solid shell must not expose optical material or restart its rim clock");
    rim.capGradient[1] = translucent;
    check(composition_liquid_rim_clock_required(rim),
        "A cap becoming translucent during expansion must restart visible rim animation");
    rim.flags |= 2u;
    check(!composition_liquid_rim_clock_required(rim),
        "A static rim must remain still on a translucent cap");
    rim.flags = 0u;
    rim.opacity = 0.0f;
    check(!composition_liquid_rim_clock_required(rim),
        "An invisible shell must not animate its rim");
    rim.opacity = 1.0f;
    rim.liquidRim = 0.0f;
    check(!composition_liquid_rim_clock_required(rim),
        "A disabled rim must not schedule its native clock");
    rim.liquidRim = 0.6f;
    rim.paintCapGradient &= ~1u;
    rim.capGradient[1] = 1.0f;
    check(composition_liquid_rim_clock_required(rim),
        "Packed cap colour without the paint flag must not suppress a visible rim");
    VibranceCompositionRegion notification {};
    notification.material = 2u;
    notification.liquidBackend = 2u;
    notification.width = 376.0f;
    notification.height = 80.0f;
    notification.liquidTintRed = 58.0f / 255.0f;
    notification.liquidTintGreen = 58.0f / 255.0f;
    notification.liquidTintBlue = 64.0f / 255.0f;
    notification.tintAlpha = 0.0f;
    notification.liquidTintAlpha = 0.8f;
    notification.liquidRefraction = 0.0f;
    constexpr std::uint32_t windowsBuild = 22631u;
    const auto sameGraph = [](const auto& previous, const auto& next, bool shaderOnly) {
        return same_composition_region_effect_graph(previous, next, shaderOnly, windowsBuild, true);
    };
    auto refracting = notification;
    refracting.liquidRefraction = 0.5f;
    check(composition_fallback_lens_source(refracting, 22621u, true) == CompositionLensSource::eHost &&
        composition_fallback_lens_source(refracting, windowsBuild, true) == CompositionLensSource::eHost &&
        composition_fallback_lens_source(refracting, 22000u, true) == CompositionLensSource::eNone &&
        composition_fallback_lens_source(refracting, windowsBuild, false) == CompositionLensSource::eNone,
        "Windows 11 22H2 and later must use the Composition lens when native glass is unavailable");
    check(composition_fallback_lens_source(notification, windowsBuild, true) == CompositionLensSource::eNone &&
        !sameGraph(notification, refracting, false) && sameGraph(notification, refracting, true),
        "Starting fallback refraction must create lens visuals while retaining an active native graph");
    auto stronger = refracting;
    stronger.liquidRefraction = 0.75f;
    check(sameGraph(refracting, stronger, false),
        "Changing fallback refraction must reuse the Composition lens");
    auto masked = refracting;
    masked.viewportFade[3] = 1.0f;
    check(composition_fallback_lens_source(masked, windowsBuild, true) == CompositionLensSource::eHost &&
        !sameGraph(refracting, masked, false),
        "Viewport-faded glass must build a masked lens for the host backdrop");
    auto acrylic = refracting;
    acrylic.material = 1u;
    check(composition_fallback_lens_source(acrylic, windowsBuild, true) == CompositionLensSource::eNone,
        "System acrylic must not acquire a fallback refraction lens");
    auto portable = refracting;
    portable.liquidBackend = 0u;
    check(composition_fallback_lens_source(portable, 22000u, true) == CompositionLensSource::eScene &&
        composition_fallback_lens_source(portable, windowsBuild, false) == CompositionLensSource::eScene,
        "Existing Composition lens callers must work when the host backdrop is unavailable");
    check(composition_fallback_lens_source(portable, windowsBuild, true) == CompositionLensSource::eHost,
        "A region submitted directly to Composition must refract the host backdrop too");
    auto clearer = portable;
    clearer.liquidRefraction = 0.1f;
    check(sameGraph(portable, clearer, false),
        "A Composition backdrop must update refraction in place when the slider moves");
    clearer.liquidRefraction = 0.0f;
    check(!sameGraph(portable, clearer, false),
        "Zero refraction must remove the host lens for a direct Composition region");
    const auto tint = composition_fallback_tint(notification);
    check(tint == std::array<float, 4> { 58.0f / 255.0f, 58.0f / 255.0f, 64.0f / 255.0f, 0.8f },
        "Notification fallback must retain its Liquid Glass tint when system tint is transparent");
    for (const float intensity : { 0.0f, 0.25f, 1.0f, 0.8f })
    {
        auto changed = notification;
        changed.liquidTintAlpha = intensity;
        check(composition_fallback_tint(changed)[3] == intensity,
            "Fallback tint must honour clear, intermediate and opaque slider values");
        check(sameGraph(notification, changed, false) == (intensity == 0.8f),
            "A changed fallback tint must invalidate retained card visuals");
        check(sameGraph(notification, changed, true),
            "A DWM tint uniform update must retain its native marker graph");
    }
    auto coloured = notification;
    auto frosted = notification;
    frosted.liquidBlur = 0.45f;
    check(!sameGraph(notification, frosted, false) &&
        sameGraph(notification, frosted, true),
        "Frost must update a fallback blur graph while remaining a uniform update in the native lens");
    coloured.liquidTintRed = 0.9f;
    check(!sameGraph(notification, coloured, false),
        "Changing the notification palette must refresh fallback tint colour");
    auto moved = notification;
    moved.x = 20.0f;
    moved.y = 40.0f;
    moved.width = 320.0f;
    moved.height = 90.0f;
    moved.topLeftRadius = 18.0f;
    moved.opacity = 0.5f;
    check(sameGraph(notification, moved, false),
        "Notification scroll, resize and fade must retain a compatible fallback graph");
    auto system = notification;
    system.material = 1u;
    system.tintRed = 0.1f;
    system.tintGreen = 0.2f;
    system.tintBlue = 0.3f;
    system.tintAlpha = 0.4f;
    check(composition_fallback_tint(system) == std::array<float, 4> { 0.1f, 0.2f, 0.3f, 0.4f },
        "System glass must keep its own independent tint");
    system.tintAlpha = 0.5f;
    auto changedSystem = system;
    changedSystem.tintAlpha = 0.6f;
    check(!sameGraph(system, changedSystem, false),
        "System-glass tint changes must still invalidate its graph");
    return passed ? 0 : 1;
}
