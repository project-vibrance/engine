// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once
#import <AppKit/AppKit.h>

namespace vibrance::macos
{
inline NSView* create_glass_effect(NSRect frame, bool clear, NSView* content,
    NSVisualEffectMaterial material, NSVisualEffectBlendingMode blending, bool addFallbackContent)
{
    if (@available(macOS 26.0, *))
    {
        NSGlassEffectView* glass = [[NSGlassEffectView alloc] initWithFrame:frame];
        glass.style = clear ? NSGlassEffectViewStyleClear : NSGlassEffectViewStyleRegular;
        glass.contentView = content;
        glass.wantsLayer = YES;
        return glass;
    }

    NSVisualEffectView* glass = [[NSVisualEffectView alloc] initWithFrame:frame];
    glass.material = material;
    glass.blendingMode = blending;
    glass.state = NSVisualEffectStateActive;
    glass.wantsLayer = YES;
    if (addFallbackContent) [glass addSubview:content];
    return glass;
}
}
