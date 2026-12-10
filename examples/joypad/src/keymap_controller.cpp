#include "pch.h"
#include "game.h"
#include "keymap_controller.h"

namespace {
    // Locations in the original, untrimmed pics_xbox image (top-left, Y down).
    // Keep these independent of the editable connector attachment points.
    void Highlight(xx::Frame& part, XY sourceTopLeft) {
        auto& controller = gg.tp_joykb.pics_xbox;
        auto sourceCenter = sourceTopLeft + part.Size() * .5f;
        auto size = controller.Size();
        XY position{
            (sourceCenter.x - size.x * controller.anchor.x) * .22f,
            -10.f + (size.y * (1.f - controller.anchor.y) - sourceCenter.y) * .22f
        };
        gg.Quad().DrawFrame(part, position * gg.scale, { .22f * gg.scale }, 0, 2.f);
    }
}

void DrawKeymapControllerHighlights() {
    xx::GamepadState state{};
    state.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = -1.f;
    state.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = -1.f;
    // Read the already-polled cache: GameBase's convenience joy state aliases
    // thumb clicks to triggers, which would hide actual stick-button presses.
    for (auto const& joy : gg.joys) {
        xx::GamepadState sample;
        if (!xx::GamepadGetState(joy.jid, sample)) continue;
        for (size_t i = 0; i < std::size(state.buttons); ++i) {
            state.buttons[i] |= sample.buttons[i];
        }
        for (int i = 0; i < GLFW_GAMEPAD_AXIS_LEFT_TRIGGER; ++i) {
            if (std::abs(sample.axes[i]) > std::abs(state.axes[i])) state.axes[i] = sample.axes[i];
        }
        for (int i = GLFW_GAMEPAD_AXIS_LEFT_TRIGGER; i <= GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER; ++i) {
            state.axes[i] = std::max(state.axes[i], sample.axes[i]);
        }
    }

    auto& p = gg.tp_joykb;
    if (state.buttons[GLFW_GAMEPAD_BUTTON_A]) Highlight(p.pics_xbox_a, { 1738, 771 });
    if (state.buttons[GLFW_GAMEPAD_BUTTON_B]) Highlight(p.pics_xbox_b, { 1923, 610 });
    if (state.buttons[GLFW_GAMEPAD_BUTTON_X]) Highlight(p.pics_xbox_x, { 1560, 626 });
    if (state.buttons[GLFW_GAMEPAD_BUTTON_Y]) Highlight(p.pics_xbox_y, { 1744, 466 });
    if (state.buttons[GLFW_GAMEPAD_BUTTON_LEFT_BUMPER]) Highlight(p.pics_xbox_lb, { 211, 216 });
    if (state.buttons[GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER]) Highlight(p.pics_xbox_rb, { 1610, 215 });
    if (state.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] > -.9f) Highlight(p.pics_xbox_lt, { 389, 0 });
    if (state.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] > -.9f) Highlight(p.pics_xbox_rt, { 1694, 0 });
    if (state.buttons[GLFW_GAMEPAD_BUTTON_BACK]) Highlight(p.pics_xbox_map, { 808, 675 });
    if (state.buttons[GLFW_GAMEPAD_BUTTON_START]) Highlight(p.pics_xbox_menu, { 1318, 675 });

    constexpr float deadzoneSquared = .18f * .18f;
    auto stickActive = [&](int axis, int button) {
        return state.buttons[button] || state.axes[axis] * state.axes[axis]
            + state.axes[axis + 1] * state.axes[axis + 1] > deadzoneSquared;
    };
    if (stickActive(GLFW_GAMEPAD_AXIS_LEFT_X, GLFW_GAMEPAD_BUTTON_LEFT_THUMB)) {
        Highlight(p.pics_xbox_joy1, { 260, 610 });
    }
    if (stickActive(GLFW_GAMEPAD_AXIS_RIGHT_X, GLFW_GAMEPAD_BUTTON_RIGHT_THUMB)) {
        Highlight(p.pics_xbox_joy2, { 1289, 933 });
    }
    if (state.buttons[GLFW_GAMEPAD_BUTTON_DPAD_UP] || state.buttons[GLFW_GAMEPAD_BUTTON_DPAD_RIGHT]
        || state.buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN] || state.buttons[GLFW_GAMEPAD_BUTTON_DPAD_LEFT]) {
        Highlight(p.pics_xbox_dpad, { 591, 900 });
    }
}
