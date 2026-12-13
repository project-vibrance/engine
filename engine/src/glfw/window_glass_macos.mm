// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/glfw/macos_glass.h>
#include "../platform/macos/glass_effect.h"

#include <vibranceUI/glfw/window.h>

#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/common.hpp>

extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);

MacOSAutoreleaseFrame::MacOSAutoreleaseFrame()
    : pool_(objc_autoreleasePoolPush())
{
}

MacOSAutoreleaseFrame::~MacOSAutoreleaseFrame()
{
    objc_autoreleasePoolPop(pool_);
}

@interface VibranceGlassRimView : NSView
@end

@implementation VibranceGlassRimView
- (NSView*)hitTest:(NSPoint)point
{
    return nil;
}
@end

@interface VibranceGlassHostView : NSView
@property(nonatomic, strong) NSView* renderView;
@property(nonatomic, strong) NSView* effectView;
@property(nonatomic, strong) VibranceGlassRimView* rimView;
@property(nonatomic, strong) CAShapeLayer* coolRim;
@property(nonatomic, strong) CAShapeLayer* warmRim;
@property(nonatomic, strong) CAShapeLayer* brightRim;
@property(nonatomic, strong) CALayer* tintLayer;
@property(nonatomic) CGFloat tintRed;
@property(nonatomic) CGFloat tintGreen;
@property(nonatomic) CGFloat tintBlue;
@property(nonatomic) CGFloat tintAlpha;
@property(nonatomic) NSRect lastEffectFrame;
@property(nonatomic) CGFloat lastCornerRadius;
@property(nonatomic) CGFloat lastSquircleAmount;
@property(nonatomic) CGFloat lastSquirclePower;
@property(nonatomic) CGFloat lastNotchAmount;
@property(nonatomic) CGFloat lastNotchDepth;
@property(nonatomic) CGFloat lastStretchIntensity;
@property(nonatomic) BOOL lastNotched;
@property(nonatomic) BOOL pendingGlassChange;
@property(nonatomic) BOOL synchronisedPresentation;
@property(nonatomic) BOOL originalPresentsWithTransaction;
@end

@implementation VibranceGlassHostView
@end

namespace
{
    thread_local bool windowGlassBatchActive = false;
    thread_local bool windowGlassFrameActive = false;
    thread_local bool windowGlassTransactionOpen = false;

    void begin_glass_transaction()
    {
        if (windowGlassTransactionOpen) return;
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        windowGlassTransactionOpen = true;
    }

    void commit_glass_transaction()
    {
        if (!windowGlassTransactionOpen) return;
        windowGlassTransactionOpen = false;
        [CATransaction commit];
    }

    CAShapeLayer* make_rim_layer(NSColor* color)
    {
        CAShapeLayer* layer = [CAShapeLayer layer];
        layer.fillColor = nil;
        layer.strokeColor = color.CGColor;
        layer.lineCap = kCALineCapRound;
        layer.lineJoin = kCALineJoinRound;
        return layer;
    }

    void update_rim_strength(VibranceGlassHostView* host, float intensity)
    {
        if (!host.rimView) return;
        const CGFloat stretch = std::clamp(
            static_cast<CGFloat>(intensity), 0.0, 1.0);
        const CGFloat fringe = 0.85 + stretch * 1.1;
        host.coolRim.opacity = 0.34 + stretch * 0.28;
        host.warmRim.opacity = 0.27 + stretch * 0.25;
        host.brightRim.opacity = 0.35 + stretch * 0.25;
        host.coolRim.lineWidth = 2.2 + stretch * 1.5;
        host.warmRim.lineWidth = 2.2 + stretch * 1.5;
        host.brightRim.lineWidth = 1.15 + stretch * 0.8;
        host.coolRim.transform = CATransform3DMakeTranslation(-fringe, -0.35, 0.0);
        host.warmRim.transform = CATransform3DMakeTranslation(fringe, 0.35, 0.0);
    }

    CGFloat squircle_distance(CGFloat x, CGFloat y, CGFloat halfWidth,
        CGFloat halfHeight, CGFloat radius, CGFloat amount, CGFloat power)
    {
        const CGFloat safeRadius = std::clamp(radius, 0.0,
            std::min(halfWidth, halfHeight));
        const CGFloat qx = std::abs(x) - std::max(halfWidth - safeRadius, 0.0);
        const CGFloat qy = std::abs(y) - std::max(halfHeight - safeRadius, 0.0);
        const CGFloat outsideX = std::max(qx, 0.0);
        const CGFloat outsideY = std::max(qy, 0.0);
        // Along either straight edge the round and superellipse distances
        // are identical. Most contour searches land here, so avoid power
        // functions until the point is actually in a corner.
        if (outsideX == 0.0 || outsideY == 0.0)
            return outsideX + outsideY +
                std::min(std::max(qx, qy), 0.0) - safeRadius;
        const CGFloat rounded = std::hypot(outsideX, outsideY);
        const CGFloat blend = std::clamp(amount, 0.0, 1.0);
        const CGFloat cornerPower = 2.0 +
            (std::clamp(power, 2.0, 5.0) - 2.0) * blend;
        CGFloat squircle = rounded;
        if (blend > 0.0)
        {
            if (cornerPower == 4.0)
            {
                const CGFloat x2 = outsideX * outsideX;
                const CGFloat y2 = outsideY * outsideY;
                squircle = std::sqrt(std::sqrt(x2 * x2 + y2 * y2));
            }
            else
            {
                squircle = std::pow(std::pow(outsideX, cornerPower) +
                    std::pow(outsideY, cornerPower), 1.0 / cornerPower);
            }
        }
        return rounded + (squircle - rounded) * blend +
            std::min(std::max(qx, qy), 0.0) - safeRadius;
    }

    CGFloat box_distance(CGFloat x, CGFloat y, CGFloat halfWidth,
        CGFloat halfHeight)
    {
        const CGFloat qx = std::abs(x) - halfWidth;
        const CGFloat qy = std::abs(y) - halfHeight;
        return std::hypot(std::max(qx, 0.0), std::max(qy, 0.0)) +
            std::min(std::max(qx, qy), 0.0);
    }

    CGFloat notch_flare(CGFloat height, CGFloat amount, CGFloat depth)
    {
        const CGFloat progress = std::clamp((amount - 0.85) / 0.15, 0.0, 1.0);
        const CGFloat targetDepth = depth > 0.5 ? depth :
            std::clamp(height * 0.62, 0.0, 92.0);
        const CGFloat target = std::clamp(targetDepth * 0.18, 0.0, height * 0.5);
        const CGFloat ratio = std::clamp(
            (height * 0.5) / std::max(target, 0.001), 0.0, 1.0);
        const CGFloat t = ratio * progress;
        return target * t * t;
    }

    CGFloat island_distance(CGFloat x, CGFloat y, CGFloat halfWidth,
        CGFloat halfHeight, CGFloat radius, const MacOSGlassShape& shape,
        CGFloat flare)
    {
        const CGFloat amount = std::clamp(
            static_cast<CGFloat>(shape.notchAmount), 0.0, 1.0);
        const CGFloat squircleAmount = std::clamp(
            static_cast<CGFloat>(shape.squircleAmount), 0.0, 1.0);
        if (!shape.notched || amount <= 0.01)
            return squircle_distance(x, y, halfWidth, halfHeight, radius,
                squircleAmount, shape.squirclePower);

        const CGFloat topRadius = radius *
            std::clamp(1.0 - amount / 0.85, 0.0, 1.0);
        const CGFloat body = squircle_distance(x, y, halfWidth, halfHeight,
            y < 0.0 ? topRadius : radius,
            std::max(squircleAmount, amount), shape.squirclePower);
        if (flare <= 0.05) return body;

        const CGFloat topBar = box_distance(x,
            y + halfHeight - flare * 0.5,
            halfWidth + flare, flare * 0.5);
        const CGFloat cutoutY = y + halfHeight - flare;
        const CGFloat leftCutout =
            std::hypot(x + halfWidth + flare, cutoutY) - flare;
        const CGFloat rightCutout =
            std::hypot(x - halfWidth - flare, cutoutY) - flare;
        const CGFloat topFlares = std::max(topBar,
            std::max(-leftCutout, -rightCutout));
        return std::min(body, topFlares);
    }

    CGPathRef island_mask_path(CGSize bodySize, CGFloat radius,
        const MacOSGlassShape& shape, CGFloat flare, bool flipped)
    {
        const CGFloat halfWidth = bodySize.width * 0.5;
        const CGFloat halfHeight = bodySize.height * 0.5;
        const CGFloat outerWidth = halfWidth + flare + 2.0;
        constexpr int maxSteps = 384;
        const int steps = std::clamp(
            static_cast<int>(std::ceil(bodySize.height * 1.5)), 64, maxSteps);
        std::array<CGFloat, maxSteps + 1> edge {};
        for (int step = 0; step <= steps; ++step)
        {
            const CGFloat y = bodySize.height * step / steps - halfHeight;
            const auto distanceAt = [&](CGFloat x) {
                return island_distance(x, y, halfWidth, halfHeight,
                    radius, shape, flare);
            };
            CGFloat low = 0.0;
            CGFloat high = outerWidth;
            constexpr CGFloat tolerance = 0.125;
            if (step > 0)
            {
                const CGFloat previous = edge[step - 1];
                const CGFloat nearLow = std::max(previous - tolerance, 0.0);
                const CGFloat nearHigh = std::min(previous + tolerance,
                    outerWidth);
                if (distanceAt(nearLow) <= 0.0 &&
                    distanceAt(nearHigh) > 0.0)
                {
                    edge[step] = previous;
                    continue;
                }

                // Adjacent scan rows usually differ by only a few points.
                // Search near the last edge before using the full width.
                low = std::max(previous - 4.0, 0.0);
                high = std::min(previous + 4.0, outerWidth);
                if (distanceAt(low) > 0.0 || distanceAt(high) <= 0.0)
                {
                    low = 0.0;
                    high = outerWidth;
                }
            }
            if (low == 0.0 && distanceAt(0.0) > 0.0)
            {
                edge[step] = 0.0;
                continue;
            }
            while (high - low > tolerance)
            {
                const CGFloat middle = (low + high) * 0.5;
                if (distanceAt(middle) <= 0.0)
                    low = middle;
                else
                    high = middle;
            }
            edge[step] = (low + high) * 0.5;
        }

        CGMutablePathRef path = CGPathCreateMutable();
        const auto layerY = [&](int step) -> CGFloat {
            const CGFloat fromTop = bodySize.height * step / steps;
            return flipped ? fromTop : bodySize.height - fromTop;
        };
        std::array<CGPoint, (maxSteps + 1) * 2> points {};
        size_t pointCount = 0;
        CGPathMoveToPoint(path, nullptr, flare + halfWidth + edge[0],
            layerY(0));
        for (int step = 1; step <= steps; ++step)
        {
            // Consecutive equal edges are a straight segment. Preserve its
            // end points without sending every scan row to Core Graphics.
            if (step < steps && edge[step - 1] == edge[step] &&
                edge[step] == edge[step + 1])
                continue;
            points[pointCount++] = CGPointMake(
                flare + halfWidth + edge[step], layerY(step));
        }
        for (int step = steps; step >= 0; --step)
        {
            if (step > 0 && step < steps &&
                edge[step - 1] == edge[step] &&
                edge[step] == edge[step + 1])
                continue;
            points[pointCount++] = CGPointMake(
                flare + halfWidth - edge[step], layerY(step));
        }
        CGPathAddLines(path, nullptr, points.data(), pointCount);
        CGPathCloseSubpath(path);
        return path;
    }

    VibranceGlassHostView* glass_host(GLFWwindow* window)
    {
        if (!window) return nil;
        NSWindow* native = (__bridge NSWindow*)glfw_native_window_handle(window);
        NSView* content = native.contentView;
        return [content isKindOfClass:[VibranceGlassHostView class]] ?
            (VibranceGlassHostView*)content : nil;
    }


}

void macos_set_window_theme(GLFWwindow* window, bool dark)
{
    if (!window) return;
    NSWindow* native = (__bridge NSWindow*)glfw_native_window_handle(window);
    NSString* name = dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
    if (![native.appearance.name isEqualToString:name])
        native.appearance = [NSAppearance appearanceNamed:name];
}

void macos_set_window_glass_tint(GLFWwindow* window, glm::vec4 colour)
{
    VibranceGlassHostView* host = glass_host(window);
    if (!host || !host.effectView) return;
    colour = glm::clamp(colour, glm::vec4(0.0f), glm::vec4(1.0f));
    if (host.tintRed == colour.r && host.tintGreen == colour.g &&
        host.tintBlue == colour.b && host.tintAlpha == colour.a) return;
    const bool invisible = host.tintAlpha == 0.0 && colour.a == 0.0f;
    host.tintRed = colour.r;
    host.tintGreen = colour.g;
    host.tintBlue = colour.b;
    host.tintAlpha = colour.a;
    if (invisible) return;
    host.pendingGlassChange = YES;
    const bool commitImmediately = !windowGlassFrameActive && !windowGlassBatchActive;
    begin_glass_transaction();
    NSColor* tint = colour.a > 0.0f ? [NSColor colorWithSRGBRed:colour.r
        green:colour.g blue:colour.b alpha:colour.a] : nil;
    bool nativeTint = false;
    if (@available(macOS 26.0, *))
    {
        if ([host.effectView isKindOfClass:[NSGlassEffectView class]])
        {
            ((NSGlassEffectView*)host.effectView).tintColor = tint;
            nativeTint = true;
        }
    }
    if (!nativeTint)
    {
        if (!host.tintLayer && tint)
        {
            host.tintLayer = [CALayer layer];
            host.tintLayer.frame = host.effectView.bounds;
            host.tintLayer.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
            [host.effectView.layer addSublayer:host.tintLayer];
        }
        host.tintLayer.backgroundColor = tint.CGColor;
        host.tintLayer.hidden = !tint;
    }
    if (commitImmediately) commit_glass_transaction();
}

void macos_install_window_glass(GLFWwindow* window, MacOSGlassStyle style)
{
    if (!window || glass_host(window)) return;
    NSWindow* native = (__bridge NSWindow*)glfw_native_window_handle(window);
    NSView* renderView = native.contentView;
    if (!renderView) return;

    VibranceGlassHostView* host =
        [[VibranceGlassHostView alloc] initWithFrame:renderView.frame];
    host.wantsLayer = YES;
    host.layer.backgroundColor = NSColor.clearColor.CGColor;
    host.renderView = renderView;
    if (style == MacOSGlassStyle::eClear &&
        [renderView.layer isKindOfClass:[CAMetalLayer class]])
    {
        CAMetalLayer* metalLayer = (CAMetalLayer*)renderView.layer;
        host.originalPresentsWithTransaction =
            metalLayer.presentsWithTransaction;
        metalLayer.presentsWithTransaction = YES;
        host.synchronisedPresentation = YES;
    }
    NSView* effectContent = [[NSView alloc] initWithFrame:host.bounds];
    effectContent.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    host.effectView = vibrance::macos::create_glass_effect(host.bounds, style == MacOSGlassStyle::eClear, effectContent,
        NSVisualEffectMaterialUnderWindowBackground, NSVisualEffectBlendingModeBehindWindow, false);
    host.effectView.hidden = YES;
    host.lastCornerRadius = -1.0;
    host.lastStretchIntensity = -1.0;
    // The island sets this frame explicitly on each geometry change. Avoid
    // adding another autoresize pass whenever its host view changes size.
    host.effectView.autoresizingMask = NSViewNotSizable;
    // NSGlassEffectView supplies its own refractive edge on macOS 26 and
    // later. An extra chromatic stroke makes a second border outside the
    // island; retain that stroke only for the older visual-effect fallback.
    bool nativeGlassBorder = false;
    if (@available(macOS 26.0, *))
        nativeGlassBorder =
            [host.effectView isKindOfClass:[NSGlassEffectView class]];
    if (style == MacOSGlassStyle::eClear && !nativeGlassBorder)
    {
        // AppKit owns the backdrop refraction. These clipped, offset strokes
        // reinforce its chromatic edge without tinting the glass interior.
        host.rimView = [[VibranceGlassRimView alloc] initWithFrame:host.bounds];
        host.rimView.wantsLayer = YES;
        host.rimView.layer.backgroundColor = NSColor.clearColor.CGColor;
        host.rimView.hidden = YES;
        host.coolRim = make_rim_layer(
            [NSColor colorWithSRGBRed:0.34 green:0.78 blue:1.0 alpha:1.0]);
        host.warmRim = make_rim_layer(
            [NSColor colorWithSRGBRed:1.0 green:0.54 blue:0.72 alpha:1.0]);
        host.brightRim = make_rim_layer(NSColor.whiteColor);
        [host.rimView.layer addSublayer:host.coolRim];
        [host.rimView.layer addSublayer:host.warmRim];
        [host.rimView.layer addSublayer:host.brightRim];
        update_rim_strength(host, 0.0f);
    }
    renderView.frame = host.bounds;
    renderView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;

    native.opaque = NO;
    native.backgroundColor = NSColor.clearColor;
    native.contentView = host;
    [host addSubview:host.effectView positioned:NSWindowBelow relativeTo:nil];
    if (host.rimView)
        [host addSubview:host.rimView positioned:NSWindowAbove
            relativeTo:host.effectView];
    [host addSubview:renderView positioned:NSWindowAbove
        relativeTo:host.rimView ?: host.effectView];
    [native makeFirstResponder:renderView];
}

void macos_update_window_glass(
    GLFWwindow* window, glm::vec4 framebufferRect, float cornerRadius,
    MacOSGlassShape shape)
{
    VibranceGlassHostView* host = glass_host(window);
    if (!host || !host.effectView) return;

    int framebufferWidth = 0;
    int framebufferHeight = 0;
    glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
    if (framebufferWidth <= 0 || framebufferHeight <= 0) return;
    const NSRect bounds = host.bounds;
    const CGFloat scaleX = NSWidth(bounds) / framebufferWidth;
    const CGFloat scaleY = NSHeight(bounds) / framebufferHeight;
    const NSRect shellFrame = NSMakeRect(
        framebufferRect.x * scaleX,
        NSHeight(bounds) - (framebufferRect.y + framebufferRect.w) * scaleY,
        std::max(framebufferRect.z * scaleX, 0.0),
        std::max(framebufferRect.w * scaleY, 0.0));
    const CGFloat pointScale = std::min(scaleX, scaleY);
    // Native Liquid Glass already draws its own edge, so it can fill more of
    // the expanded shell. The older visual-effect fallback keeps room for
    // its separate chromatic rim.
    bool nativeGlassBorder = false;
    if (@available(macOS 26.0, *))
        nativeGlassBorder =
            [host.effectView isKindOfClass:[NSGlassEffectView class]];
    const CGFloat inset = (nativeGlassBorder ? 0.75 : 1.25) * pointScale;
    const NSRect bodyFrame = NSInsetRect(shellFrame, inset, inset);
    const CGFloat depth = std::max(0.0f, shape.notchDepth) * pointScale;
    const CGFloat flare = shape.notched ? notch_flare(
        NSHeight(bodyFrame), shape.notchAmount, depth) : 0.0;
    const NSRect frame = NSInsetRect(bodyFrame, -flare, 0.0);
    const bool hidden = NSWidth(frame) <= 0.0 || NSHeight(frame) <= 0.0;
    if (hidden && host.effectView.hidden) return;
    const CGFloat radius = std::clamp(
        static_cast<CGFloat>(cornerRadius * pointScale) - inset,
        0.0, std::min(NSWidth(bodyFrame), NSHeight(bodyFrame)) * 0.5);
    const bool geometryChanged =
        !NSEqualRects(host.lastEffectFrame, frame) ||
        host.lastCornerRadius != radius ||
        host.lastSquircleAmount != shape.squircleAmount ||
        host.lastSquirclePower != shape.squirclePower ||
        host.lastNotchAmount != shape.notchAmount ||
        host.lastNotchDepth != depth ||
        host.lastNotched != shape.notched;
    const bool stretchChanged = host.rimView &&
        host.lastStretchIntensity != shape.stretchIntensity;
    if (!hidden && !host.effectView.hidden && !geometryChanged &&
        !stretchChanged)
        return;
    host.pendingGlassChange = YES;
    const bool commitImmediately = !windowGlassFrameActive &&
        !windowGlassBatchActive;
    begin_glass_transaction();
    if (host.effectView.hidden != hidden)
        host.effectView.hidden = hidden;
    if (host.rimView && host.rimView.hidden != hidden)
        host.rimView.hidden = hidden;
    if (hidden)
    {
        if (commitImmediately) commit_glass_transaction();
        return;
    }
    if (!NSEqualRects(host.effectView.frame, frame))
        host.effectView.frame = frame;
    if (host.rimView && !NSEqualRects(host.rimView.frame, frame))
        host.rimView.frame = frame;
    if (stretchChanged)
    {
        update_rim_strength(host, shape.stretchIntensity);
        host.lastStretchIntensity = shape.stretchIntensity;
    }
    if (!geometryChanged)
    {
        if (commitImmediately) commit_glass_transaction();
        return;
    }
    host.lastEffectFrame = frame;
    host.lastCornerRadius = radius;
    host.lastSquircleAmount = shape.squircleAmount;
    host.lastSquirclePower = shape.squirclePower;
    host.lastNotchAmount = shape.notchAmount;
    host.lastNotchDepth = depth;
    host.lastNotched = shape.notched;
    const bool customContour = shape.notched || shape.squircleAmount > 0.001f;
    if (@available(macOS 26.0, *))
    {
        if (nativeGlassBorder)
        {
            // The custom contour already defines the squircle and notch. A
            // second rounded-rectangle clip cuts away their lower corners.
            NSGlassEffectView* glass = (NSGlassEffectView*)host.effectView;
            const CGFloat glassRadius = customContour ? 0.0 : radius;
            if (glass.cornerRadius != glassRadius)
                glass.cornerRadius = glassRadius;
        }
    }
    CAShapeLayer* mask = [host.effectView.layer.mask isKindOfClass:CAShapeLayer.class] ?
        (CAShapeLayer*)host.effectView.layer.mask : [CAShapeLayer layer];
    // A layer mask uses its own bounds for compositing. Keep those bounds in
    // step with the resized effect view so its antialiased corners clip the
    // native glass during expansion as well as at the settled size.
    if (!NSEqualRects(mask.frame, host.effectView.bounds))
        mask.frame = host.effectView.bounds;
    const CGPathRef path = customContour ?
        island_mask_path(bodyFrame.size, radius, shape, flare,
            host.effectView.layer.geometryFlipped) :
        CGPathCreateWithRoundedRect(
            CGRectMake(0.0, 0.0, NSWidth(frame), NSHeight(frame)),
            radius, radius, nullptr);
    mask.path = path;
    if (host.effectView.layer.mask != mask)
        host.effectView.layer.mask = mask;
    if (host.rimView)
    {
        const CGPathRef rimPath = customContour &&
            host.rimView.layer.geometryFlipped !=
                host.effectView.layer.geometryFlipped ?
            island_mask_path(bodyFrame.size, radius, shape, flare,
                host.rimView.layer.geometryFlipped) : path;
        CAShapeLayer* rimMask = [host.rimView.layer.mask isKindOfClass:CAShapeLayer.class] ?
            (CAShapeLayer*)host.rimView.layer.mask : [CAShapeLayer layer];
        if (!NSEqualRects(rimMask.frame, host.rimView.bounds))
            rimMask.frame = host.rimView.bounds;
        rimMask.path = rimPath;
        if (host.rimView.layer.mask != rimMask)
            host.rimView.layer.mask = rimMask;
        for (CAShapeLayer* rim in @[
            host.coolRim, host.warmRim, host.brightRim ])
        {
            if (!NSEqualRects(rim.frame, host.rimView.bounds))
                rim.frame = host.rimView.bounds;
            rim.path = rimPath;
        }
        if (rimPath != path) CGPathRelease(rimPath);
    }
    CGPathRelease(path);
    if (commitImmediately) commit_glass_transaction();
}

void macos_remove_window_glass(GLFWwindow* window)
{
    VibranceGlassHostView* host = glass_host(window);
    if (!host) return;
    NSWindow* native = (__bridge NSWindow*)glfw_native_window_handle(window);
    NSView* renderView = host.renderView;
    if (host.synchronisedPresentation &&
        [renderView.layer isKindOfClass:[CAMetalLayer class]])
    {
        ((CAMetalLayer*)renderView.layer).presentsWithTransaction =
            host.originalPresentsWithTransaction;
    }
    [renderView removeFromSuperview];
    native.contentView = renderView;
    [native makeFirstResponder:renderView];
}

void macos_begin_window_glass_frame(GLFWwindow* window)
{
    if (!glass_host(window).synchronisedPresentation) return;
    windowGlassFrameActive = true;
}

void macos_prepare_window_glass_presentation(GLFWwindow* window)
{
    VibranceGlassHostView* host = glass_host(window);
    if (!host.synchronisedPresentation ||
        ![host.renderView.layer isKindOfClass:[CAMetalLayer class]]) return;
    CAMetalLayer* layer = (CAMetalLayer*)host.renderView.layer;
    // The glass and drawable need one transaction only while the contour or
    // rim is changing. A static glass mask can use direct Metal presentation.
    if (layer.presentsWithTransaction != host.pendingGlassChange)
        layer.presentsWithTransaction = host.pendingGlassChange;
}

void macos_end_window_glass_frame(GLFWwindow* window)
{
    VibranceGlassHostView* host = glass_host(window);
    if (!host.synchronisedPresentation) return;
    host.pendingGlassChange = NO;
    windowGlassFrameActive = false;
    if (windowGlassBatchActive) return;
    commit_glass_transaction();
}

void macos_begin_glass_batch()
{
    if (windowGlassBatchActive) return;
    windowGlassBatchActive = true;
}

void macos_end_glass_batch()
{
    if (!windowGlassBatchActive) return;
    windowGlassBatchActive = false;
    commit_glass_transaction();
}
