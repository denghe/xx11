#include "pch.h"
#include "game.h"
#include "scene_joyanim.h"

#include <cmath>
#include <numbers>

namespace {
    constexpr float joyScale{ 1.2f };       // group scale, design pixels
    constexpr float capEnlarge{ 1.1f };    // cap is 10% larger
    constexpr XY groupPos[2]{ { -320, 0 }, { 320, 0 } };
}

void SceneJoyAnim::Init() {
    gg.SetUIKeyboardHandler({});
}

void SceneJoyAnim::Draw() {
    auto& p = gg.tp_joykb;
    xx::Frame* caps[2]{ &p.pics_xbox_joy1cap, &p.pics_xbox_joy2cap };

    auto scale = joyScale * gg.scale;
    // One turn per second, repeating forever.
    auto angle = std::fmod(gg.time, 1.f) * 2.f * std::numbers::pi_v<float>;
    auto dir = XY{ std::cos(angle), std::sin(angle) };

    for (size_t i = 0; i < 2; ++i) {
        auto basePos = groupPos[i] * gg.scale;
        gg.Quad().DrawFrame(p.pics_xbox_joybase, basePos, scale);

        // The enlargement adds this much to the cap radius: that difference is the orbit radius.
        auto radius = caps[i]->Size().x * .5f * scale * (capEnlarge - 1.f);
        auto capPos = basePos + capCenter[i] * scale + dir * radius;
        gg.Quad().DrawFrame(*caps[i], capPos, scale * capEnlarge);
    }
}
