#pragma once

#include "pch.h"

struct SceneKeymap : xx::SceneBase {
    xx::Shared<xx::Node> ui, canvas, toolbar;
    xx::Shared<xx::Skin> editorSkin;
    xx::Shared<xx::Label> status;
    xx::Shared<xx::LabelButton> dragButton, textButton;
    std::vector<xx::Shared<xx::Node>> textNodes;
    std::vector<xx::Shared<xx::TextInput>> inputs;
    bool editor{}, textMode{}, mouseWasDown{}, dirty{};
    bool pendingModeChange{}, requestedTextMode{}, pendingReturn{};
    bool escapeWasDown{}, saveWasDown{};
    int32_t dragEntry{ -1 }, dragPoint{ -1 }, hoverEntry{ -1 };
    int32_t selectedEntry{ -1 };
    XY lastMouse{};
    float saveAt{};
    void Init();
    void InitCanvas(bool editor_);
    void BuildTextNodes();
    void RefreshTextNode(size_t index);
    void SetTextMode(bool value);
    void MarkChanged();
    bool Save();
    void FinishDrag();
    void Update() override;
    void Draw() override;
    void OnResize(bool modeChanged_) override;
    void OnFocus(bool focused_) override;
};
