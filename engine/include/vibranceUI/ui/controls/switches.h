// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/ui/controls/common.h>

struct UiSwitchControlComponent
{
    bool checked = false;
    entt::entity knob = entt::null;
    glm::vec2 offOffset { 0.0f };
    glm::vec2 onOffset { 0.0f };
    glm::vec2 currentOffset { 0.0f };
    glm::vec2 knobBaseSize { 0.0f };
    glm::vec2 dragPressPoint { 0.0f };
    bool dragging = false;
    bool dragCrossed = false;
    bool suppressClick = false;
    bool shownChecked = false;
    bool liquidThumbEnabled = false;
    float liquidThumbScale = 1.0f;
    float liquidThumbVelocity = 0.0f;
    UiLiquidInteractionState liquidInteraction;
    double lastThumbUpdateSeconds = 0.0;
    float knobVelocity = 0.0f;
    float trackProgress = 0.0f;
    float trackStart = 0.0f;
    float trackElapsedSeconds = 0.0f;
    float animationDurationSeconds = 0.27f;
    bool animateKnob = true;
    bool animating = false;
    ShapeStyleComponent offIdle;
    ShapeStyleComponent offHovered;
    ShapeStyleComponent offPressed;
    ShapeStyleComponent onIdle;
    ShapeStyleComponent onHovered;
    ShapeStyleComponent onPressed;
    std::function<void(bool, const PointerInputEvent&)> onChanged;
};

inline constexpr float ui_switch_knob_frequency = 13.3f;
inline constexpr float ui_switch_knob_damping = 0.72f;

struct UiSwitchOptions
{
    bool checked = false;
    bool enabled = true;
    float minimumWidthRatio = 2.25f;
    float knobInset = 0.0f;
    float knobWidthRatio = 1.58f;
    float knobEdgeSoftness = 0.5f;
    bool knobSdfEdges = true;
    float animationDurationSeconds = 0.27f;
    bool animateKnob = true;
    std::string offColor = "rgba(231, 231, 234, 0.94)";
    std::string offHoveredColor = "rgba(231, 231, 234, 0.94)";
    std::string offPressedColor = "rgba(210, 210, 213, 0.94)";
    std::string offOutlineColor = "rgba(0, 0, 0, 0.07)";
    std::string onColor = "#007AFFFF";
    std::string onHoveredColor = "#007AFFFF";
    std::string onPressedColor = "#006EE6FF";
    std::string onOutlineColor = "#0068DDFF";
    std::string knobColor = "#FFFFFFFF";
    std::string knobOutlineColor = "#00000000";
    float trackOutlineWidth = 0.8f;
    float knobOutlineWidth = 0.0f;
    std::function<void(bool, const PointerInputEvent&)> onChanged;
};

inline std::string ui_switch_pressed_colour(const std::string& resting)
{
    auto colour = renderer2d_hex_color(resting);
    const float luminance = glm::dot(glm::vec3(colour), glm::vec3(0.2126f, 0.7152f, 0.0722f));
    const glm::vec3 pressed = luminance < 0.25f && std::max({ colour.r, colour.g, colour.b }) < 0.5f ?
        glm::mix(glm::vec3(colour), glm::vec3(1.0f), 0.09f) : glm::vec3(colour) * 0.91f;
    const auto channel = [](float value) {
        return static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    };
    return std::format("#{:02X}{:02X}{:02X}{:02X}", channel(pressed.r), channel(pressed.g),
        channel(pressed.b), channel(colour.a));
}

inline UiSwitchOptions ui_switch_options_from_theme(const UiTheme& theme, bool checked = false)
{

    UiSwitchOptions options = {};
    options.checked = checked;
    options.offColor = theme.surfaceMuted;
    options.offHoveredColor = options.offColor;
    options.offPressedColor = ui_switch_pressed_colour(options.offColor);
    options.offOutlineColor = theme.settingsPanel.cardOutline;
    options.onColor = theme.accent;
    options.onHoveredColor = options.onColor;
    options.onPressedColor = ui_switch_pressed_colour(options.onColor);
    options.onOutlineColor = theme.accentPressed;
    return options;
}

inline glm::vec2 ui_switch_target_offset(const UiSwitchControlComponent& control)
{
    return control.shownChecked ? control.onOffset : control.offOffset;
}

inline void ui_update_switch_track_visual(Renderer2DScene& scene, entt::entity entity,
    const UiSwitchControlComponent& control)
{
    auto* visual = scene.registry().try_get<ButtonVisualComponent>(entity);
    if (!visual) return;

    const float position = std::clamp(control.trackProgress, 0.0f, 1.0f);
    const auto blend = [position](const ShapeStyleComponent& off, const ShapeStyleComponent& on) {
        if (position <= 0.0f) return off;
        if (position >= 1.0f) return on;
        auto paint = off;
        paint.color0 = glm::mix(off.color0, on.color0, position);
        paint.color1 = glm::mix(off.color1, on.color1, position);
        paint.outlineColor = glm::mix(off.outlineColor, on.outlineColor, position);
        return paint;
    };
    visual->idle = blend(control.offIdle, control.onIdle);
    visual->hovered = blend(control.offHovered, control.onHovered);
    visual->pressed = blend(control.offPressed, control.onPressed);
    ui_update_button_visual(scene, entity);
}

inline void ui_apply_switch_knob_offset(
    Renderer2DScene& scene,
    entt::entity entity,
    UiSwitchControlComponent& control,
    glm::vec2 offset)
{
    entt::registry& registry = scene.registry();
    if (control.knob == entt::null || !registry.valid(control.knob))
    {
        control.currentOffset = offset;
        return;
    }

    if (Layout2DComponent* layout = registry.try_get<Layout2DComponent>(control.knob))
    {
        layout->anchorMin = ui_alignment_anchor(UiAlignment::eMiddleLeft);
        layout->anchorMax = layout->anchorMin;
        layout->pivot = ui_alignment_pivot(UiAlignment::eMiddleLeft);
        layout->offset = offset;
        if (control.liquidThumbEnabled)
            if (const auto* shape = registry.try_get<ShapeComponent>(control.knob))
                layout->offset.x -= (shape->size.x - control.knobBaseSize.x) * 0.5f;
    }
    control.currentOffset = offset;
    scene.mark_dirty(control.knob);
}

inline void ui_start_switch_knob_animation(Renderer2DScene& scene, entt::entity entity)
{
    entt::registry& registry = scene.registry();
    UiSwitchControlComponent* control = registry.try_get<UiSwitchControlComponent>(entity);
    if (!control)
    {
        return;
    }

    if (!control->dragging) control->shownChecked = control->checked;
    if (!control->animateKnob || control->animationDurationSeconds <= 0.001f)
    {
        control->animating = false;
        control->knobVelocity = 0.0f;
        control->trackProgress = control->shownChecked ? 1.0f : 0.0f;
        ui_apply_switch_knob_offset(scene, entity, *control, ui_switch_target_offset(*control));
        ui_update_switch_track_visual(scene, entity, *control);
        return;
    }

    control->trackStart = control->trackProgress;
    control->trackElapsedSeconds = 0.0f;
    control->animating = true;
    scene.activate_dynamic(entity, 0.8f);
    if (control->knob != entt::null && registry.valid(control->knob))
    {
        scene.activate_dynamic(control->knob, 0.8f);
        scene.mark_dirty(control->knob);
    }
    scene.mark_dirty(entity);
}

inline void ui_update_switch_geometry(Renderer2DScene& scene, entt::entity entity)
{
    auto& registry = scene.registry();
    auto* captured = registry.try_get<UiSwitchControlComponent>(entity);
    if (!captured) return;
    auto& control = *captured;
    if (!registry.valid(control.knob) || control.knobBaseSize.x <= 0.0f || control.knobBaseSize.y <= 0.0f) return;
    const auto size = ui_switch_thumb_lift(control.knobBaseSize,
        std::clamp((control.liquidThumbScale - 1.0f) * 4.0f, 0.0f, 1.0f));
    auto* shape = registry.try_get<ShapeComponent>(control.knob);
    if (shape && shape->size != size)
    {
        shape->size = size;
        shape->set_corner_radius(std::min(size.x, size.y) * 0.5f);
        if (auto* layout = registry.try_get<Layout2DComponent>(control.knob)) layout->size = size;
        ui_apply_switch_knob_offset(scene, entity, control, control.currentOffset);
        ui_mark_direct_manipulation_dirty(scene, control.knob);
    }
}

inline void ui_update_switch_visual(Renderer2DScene& scene, entt::entity entity)
{
    entt::registry& registry = scene.registry();
    UiSwitchControlComponent* control = registry.try_get<UiSwitchControlComponent>(entity);
    if (!control)
    {
        return;
    }

    if (!control->dragging && control->shownChecked != control->checked)
    {
        control->shownChecked = control->checked;
        control->animating = false;
    }
    if (!control->animating)
    {
        control->trackProgress = control->shownChecked ? 1.0f : 0.0f;
        control->knobVelocity = 0.0f;
    }
    ui_update_switch_track_visual(scene, entity, *control);

    if (control->knob != entt::null && registry.valid(control->knob))
    {
        if (!control->animating)
        {
            ui_apply_switch_knob_offset(scene, entity, *control, ui_switch_target_offset(*control));
        }
        scene.mark_dirty(control->knob);
    }
}

inline void ui_update_switch_animations(Renderer2DScene& scene, double currentTimeSeconds)
{
    entt::registry& registry = scene.registry();
    auto view = registry.view<UiSwitchControlComponent>();
    view.each([&](entt::entity entity, UiSwitchControlComponent& control) {
        if (control.dragging)
        {
            const auto* button = registry.try_get<ButtonInputComponent>(entity);
            if (!button || !button->enabled || !button->leftPressed)
            {
                control.dragging = false;
                if (control.shownChecked != control.checked)
                {
                    control.shownChecked = control.checked;
                    ui_start_switch_knob_animation(scene, entity);
                }
            }
        }
        const double thumbDelta = control.lastThumbUpdateSeconds > 0.0 ?
            currentTimeSeconds - control.lastThumbUpdateSeconds : 0.0;
        control.lastThumbUpdateSeconds = currentTimeSeconds;
        const float previousScale = control.liquidThumbScale;
        if (control.liquidThumbEnabled)
        {
            ui_update_liquid_interaction(control.liquidInteraction, control.dragging,
                ui_switch_thumb_motion, thumbDelta);
            control.liquidThumbScale = 1.0f + 0.25f * control.liquidInteraction.formation;
            control.liquidThumbVelocity = 0.25f * control.liquidInteraction.velocity;
        }
        else
        {
            control.liquidThumbScale = 1.0f;
            control.liquidThumbVelocity = 0.0f;
        }
        ui_update_switch_geometry(scene, entity);
        if (previousScale != control.liquidThumbScale)
            ui_mark_direct_manipulation_dirty(scene, entity);
        if (!control.animating)
        {
            return;
        }

        const float delta = static_cast<float>(std::clamp(thumbDelta, 0.0,
            control.trackElapsedSeconds > 0.0f ? 0.1 : 1.0 / 60.0));
        const float target = ui_switch_target_offset(control).x;
        auto offset = control.currentOffset;
        ui_damped_spring_step(offset.x, control.knobVelocity, target, delta,
            ui_switch_knob_frequency, ui_switch_knob_damping);
        control.trackElapsedSeconds += delta;
        const float progress = control.trackElapsedSeconds / std::max(control.animationDurationSeconds, 0.001f);
        control.trackProgress = glm::mix(control.trackStart, control.shownChecked ? 1.0f : 0.0f,
            ui_timing_curve(progress, ui_standard_ease));
        const bool settled = progress >= 1.0f && std::abs(offset.x - target) < 0.02f &&
            std::abs(control.knobVelocity) < 0.5f;
        if (settled)
        {
            offset.x = target;
            control.knobVelocity = 0.0f;
            control.animating = false;
        }
        ui_apply_switch_knob_offset(scene, entity, control, offset);
        ui_update_switch_track_visual(scene, entity, control);
        if (!settled)
        {
            scene.activate_dynamic(entity, 1.0f / 30.0f);
            if (control.knob != entt::null && registry.valid(control.knob))
            {
                scene.activate_dynamic(control.knob, 1.0f / 30.0f);
            }
        }
    });
}

inline void ui_move_switch_drag(Renderer2DScene& scene, entt::entity entity,
    UiSwitchControlComponent& control, glm::vec2 point)
{
    const auto track = ui_entity_base_framebuffer_rect(scene.registry(), entity);
    const float centre = track.x + track.z * 0.5f;
    const bool right = point.x >= centre;
    if (!control.dragCrossed && right == (control.dragPressPoint.x >= centre)) return;
    control.dragCrossed = true;
    if (control.shownChecked == right) return;
    control.shownChecked = right;
    ui_start_switch_knob_animation(scene, entity);
}

inline void ui_finish_switch_drag(Renderer2DScene& scene, entt::entity entity, glm::vec2 point)
{
    auto& registry = scene.registry();
    auto* control = registry.try_get<UiSwitchControlComponent>(entity);
    if (!control || !control->dragging) return;
    control->liquidInteraction.point = point;
    ui_move_switch_drag(scene, entity, *control, point);
    control->dragging = false;
    control->suppressClick = control->dragCrossed;
    scene.activate_dynamic(entity, 0.3f);
    if (!control->dragCrossed || control->checked == control->shownChecked) return;
    const bool checked = control->shownChecked;
    control->checked = checked;
    auto callback = control->onChanged;
    if (callback) callback(checked, PointerInputEvent { entity, point, PointerButton::eLeft });
}

inline void ui_update_switch_drag(Renderer2DScene& scene, UiInputState& state,
    bool leftPressed, bool hasPoint, glm::vec2 point)
{
    auto& registry = scene.registry();
    const auto entity = state.pressedInputEntity;
    auto* control = registry.try_get<UiSwitchControlComponent>(entity);
    if (!control || !hasPoint) return;
    const auto* button = registry.try_get<ButtonInputComponent>(entity);
    if (!button || !button->enabled) return;
    if (!leftPressed)
    {
        ui_finish_switch_drag(scene, entity, point);
        return;
    }
    if (!control->dragging)
    {
        control->dragging = true;
        control->dragCrossed = false;
        control->suppressClick = false;
        control->dragPressPoint = point;
    }


    control->liquidInteraction.point = point;
    ui_move_switch_drag(scene, entity, *control, point);
}

inline UiControlHandle ui_create_switch(
    UiBuilder& ui,
    entt::entity parent,
    UiAlignment alignment,
    glm::vec2 offset,
    glm::vec2 size,
    int32_t layer,
    uint32_t order,
    UiSwitchOptions options = {})
{
    Renderer2DScene& scene = ui.scene();
    entt::registry& registry = ui.registry();
    const glm::vec2 trackSize {
        std::max(size.x, size.y * std::max(options.minimumWidthRatio, 1.0f)),
        size.y
    };
    const float knobInset = std::clamp(options.knobInset > 0.0f ? options.knobInset : trackSize.y / 12.0f, 1.0f, std::max(trackSize.y * 0.45f, 1.0f));
    const float knobHeight = std::max(trackSize.y - knobInset * 2.0f, 2.0f);
    const float knobWidth = std::clamp(
        knobHeight * std::max(options.knobWidthRatio, 1.0f),
        knobHeight,
        std::max(trackSize.x - knobInset * 2.0f, knobHeight));
    UiControlHandle handle = {};
    handle.root = scene.create_shape(
        { 0.0f, 0.0f },
        scaled_size(trackSize.x, trackSize.y, ui.scale()),
        ui_macos26_control_style(ui, options.offColor, options.offOutlineColor, options.trackOutlineWidth, 1.0f),
        Renderer2DPrimitive::eRoundedRectangle);
    ui.set_shape(handle.root, trackSize.y * 0.5f);
    ui.set_layer(handle.root, layer, order);
    ui.attach_aligned(handle.root, parent, alignment, scaled_offset(offset.x, offset.y, ui.scale()), scaled_size(trackSize.x, trackSize.y, ui.scale()));

    handle.knob = scene.create_shape(
        { 0.0f, 0.0f },
        scaled_size(knobWidth, knobHeight, ui.scale()),
        ui_macos26_control_style(ui, options.knobColor, options.knobOutlineColor, options.knobOutlineWidth, 1.0f),
        Renderer2DPrimitive::eRoundedRectangle);
    if (ShapeStyleComponent* knobStyle = registry.try_get<ShapeStyleComponent>(handle.knob))
    {
        knobStyle->edgeSoftness = scaled_scalar(options.knobEdgeSoftness, ui.scale());
    }
    ui.set_shape(handle.knob, knobHeight * 0.5f, options.knobSdfEdges);
    ui.set_layer(handle.knob, layer + 1, order);
    ui.attach_aligned(handle.knob, handle.root, UiAlignment::eMiddleLeft, scaled_offset(knobInset, 0.0f, ui.scale()), scaled_size(knobWidth, knobHeight, ui.scale()));

    auto& knobShadow = ui.add_shadow(handle.knob, { 0.0f, 0.0f }, 8.0f, 0.12f);
    knobShadow.spread = 0.0f;
    knobShadow.outsideOnly = true;

    UiSwitchControlComponent control = {};
    control.checked = control.shownChecked = options.checked;
    control.trackProgress = options.checked ? 1.0f : 0.0f;
    control.knob = handle.knob;
    control.offOffset = scaled_offset(knobInset, 0.0f, ui.scale());
    control.onOffset = scaled_offset(trackSize.x - knobInset - knobWidth, 0.0f, ui.scale());
    control.currentOffset = control.checked ? control.onOffset : control.offOffset;
    control.knobBaseSize = scaled_size(knobWidth, knobHeight, ui.scale());
    control.animationDurationSeconds = std::max(options.animationDurationSeconds, 0.0f);
    control.animateKnob = options.animateKnob;
    control.offIdle = ui_macos26_control_style(ui, options.offColor, options.offOutlineColor, options.trackOutlineWidth, 1.0f);
    control.offHovered = ui_macos26_control_style(ui, options.offHoveredColor, options.offOutlineColor, options.trackOutlineWidth, 1.0f);
    control.offPressed = ui_macos26_control_style(ui, options.offPressedColor, options.offOutlineColor, options.trackOutlineWidth, 1.0f);
    control.onIdle = ui_macos26_control_style(ui, options.onColor, options.onOutlineColor, options.trackOutlineWidth, 1.0f);
    control.onHovered = ui_macos26_control_style(ui, options.onHoveredColor, options.onOutlineColor, options.trackOutlineWidth, 1.0f);
    control.onPressed = ui_macos26_control_style(ui, options.onPressedColor, options.onOutlineColor, options.trackOutlineWidth, 1.0f);
    control.onChanged = std::move(options.onChanged);
    registry.emplace<UiSwitchControlComponent>(handle.root, std::move(control));

    ButtonInputComponent button = {};
    button.enabled = options.enabled;
    button.onPress = [scenePtr = &scene, entity = handle.root](const PointerInputEvent& event) {
        if (event.button != PointerButton::eLeft) return;
        auto& captured = scenePtr->registry().get<UiSwitchControlComponent>(entity);
        captured.dragging = true;
        captured.liquidInteraction.point = event.framebufferPosition;
        captured.dragCrossed = false;
        captured.suppressClick = false;
        captured.dragPressPoint = event.framebufferPosition;
    };
    button.onRelease = [scenePtr = &scene, entity = handle.root](const PointerInputEvent& event) {
        if (event.button == PointerButton::eLeft)
            ui_finish_switch_drag(*scenePtr, entity, event.framebufferPosition);
    };
    button.onClick = [scenePtr = &scene, entity = handle.root](const PointerInputEvent& event) {
        entt::registry& capturedRegistry = scenePtr->registry();
        UiSwitchControlComponent* captured = capturedRegistry.try_get<UiSwitchControlComponent>(entity);
        if (!captured)
        {
            return;
        }
        if (captured->suppressClick)
        {
            captured->suppressClick = false;
            return;
        }
        captured->checked = captured->shownChecked = !captured->checked;
        const bool checked = captured->checked;
        auto callback = captured->onChanged;
        ui_start_switch_knob_animation(*scenePtr, entity);
        ui_update_switch_visual(*scenePtr, entity);
        if (callback)
        {
            callback(checked, event);
        }
    };
    registry.emplace<ButtonInputComponent>(handle.root, std::move(button));
    registry.emplace<ButtonVisualComponent>(handle.root, ui_macos26_button_visual(ui, false));
    StretchDynamicsOptions gesture {};
    gesture.axes = eStretchDynamicsHorizontal;
    gesture.stretchSelf = false;
    gesture.stretchDescendants = false;
    gesture.consumeClickAfterDrag = false;
    gesture.dragResponse = 0.10f;
    gesture.returnDampingFraction = 0.78f;
    gesture.onChanged = [scenePtr = &scene, entity = handle.root](const StretchDynamicsEvent& event) {
        auto& captured = scenePtr->registry().get<UiSwitchControlComponent>(entity);
        if (captured.dragging) ui_move_switch_drag(*scenePtr, entity, captured, event.framebufferPosition);
    };
    gesture.onRelease = [scenePtr = &scene, entity = handle.root](const StretchDynamicsEvent& event) {
        ui_finish_switch_drag(*scenePtr, entity, event.framebufferPosition);
    };
    ui_enable_stretch_dynamics(scene, handle.root, std::move(gesture));
    ui_update_switch_visual(scene, handle.root);
    return handle;
}

