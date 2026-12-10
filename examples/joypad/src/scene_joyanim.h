#pragma once
#include "pch.h"

// Two joystick groups side by side: base + joy1cap on the left, base + joy2cap on
// the right. Each cap is aligned onto its base to form the complete joystick, then
// enlarged 10% and circled around that aligned center with the radius the
// enlargement added, one turn per second, forever.
struct SceneJoyAnim : xx::SceneBase {
    // Cap center relative to the base anchor point, in base frame pixels, screen
    // space (Y up). Measured from pics/xbox_joy1.png and pics/xbox_joy2.png, where
    // the 292x255 cap frame sits at (27, 62) and (26, 62) inside the 336x319 base
    // frame: cap center (173, 189.5) / (172, 189.5) against base anchor (168, 159.5).
    static constexpr XY capCenter[2]{ { 5, -30 }, { 4, -30 } };

    void Init();
    void Draw() override;
};
