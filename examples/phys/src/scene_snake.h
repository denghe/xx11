#pragma once
#include "pch.h"
#include "snake_motion.h"

struct SceneSnake : xx::SceneBase {
    snake::Motion motion;
    xx::Frame head, body, tail;
    xx::Shared<xx::Node> ui, panel;
    xx::Shared<xx::TextInput> minimumInput, maximumInput;
    xx::Shared<xx::Label> angleStatus;
    bool showAttachments{true};

    void Init();
    void Update() override;
    void Draw() override;
    void OnResize(bool modeChanged_) override;
    void ApplyAngles();
    XY ToScreen(snake::Vec2 point) const;
};
