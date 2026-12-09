#pragma once

#include "pch.h"

struct SceneKeymap : xx::SceneBase {
    xx::Shared<xx::Node> ui;
    void Init();
    void Draw() override;
    void OnResize(bool modeChanged_) override;
};
