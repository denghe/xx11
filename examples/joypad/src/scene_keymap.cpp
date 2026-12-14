#include "pch.h"
#include "game.h"
#include "keymap_layout.h"
#include "scene_keymap.h"
#include "scene_keymap_editor.h"
#include <source_location>

namespace {
    namespace colors {
        using namespace xx::literals;
        constexpr auto hintText = 0xAABFCC_rgb;
        constexpr auto dialogOverlay = 0x000000AA_rgba;
        constexpr auto dialogBorder = 0x4D988D_rgb;
        constexpr auto pickerBackground = 0x1F3041_rgb;
        constexpr auto selectedNode = 0xF8CC6D_rgb;
        constexpr auto textHover = 0x314C5A_rgb;
    }

    void Rect(XY center, XY size, xx::RGBA8 color) {
        auto& dot = gg.tp_base.ui_dot;
        gg.Quad().DrawFrame(dot, center * gg.scale,
            size * gg.scale, 0, 1, color);
    }

    struct KeymapColorDialogBlocker : xx::MouseEventHandlerNode {
        int32_t OnMouseDown(int32_t) override { return visible && enabled; }
        int32_t OnMouseMove() override { return visible && enabled; }
        void Draw() override {
            Rect({}, size, colors::dialogOverlay);
            Rect({}, { 584, 434 }, colors::dialogBorder);
            Rect({}, { 580, 430 }, keymapColors::panel);
        }
    };

    XY TextMin(KeymapEntry const& entry) {
        return entry.textPos - GetKeymapTextSize(entry) * entry.anchor;
    }

    bool TextHit(KeymapEntry const& entry, XY mouse) {
        if (!entry.HasText()) return false;
        auto min = TextMin(entry) - XY{ 6, 4 };
        auto max = min + GetKeymapTextSize(entry) + XY{ 12, 8 };
        return mouse.x >= min.x && mouse.x <= max.x && mouse.y >= min.y && mouse.y <= max.y;
    }

    // Keep text reachable without allowing it to cover the toolbar.
    void MoveText(KeymapEntry& entry, XY delta) {
        auto size = GetKeymapTextSize(entry);
        auto min = TextMin(entry);
        delta.x = std::clamp(delta.x, -606.f - min.x, std::max(-606.f - min.x, 606.f - min.x - size.x));
        delta.y = std::clamp(delta.y, -338.f - min.y, std::max(-338.f - min.y, 338.f - min.y - size.y));
        MoveKeymapText(entry, delta);
    }
}

void SceneKeymap::Init() { InitCanvas(false); }

void SceneKeymap::InitCanvas(bool editor_) {
    editor = editor_;
    gg.SetUIKeyboardHandler({});
    ui.Emplace()->InitRoot(gg.scale);
    canvas = ui->Make<xx::Node>();
    canvas->Init();
    toolbar = ui->Make<xx::Node>();
    toolbar->Init();
    auto buttonCfg = gg.uiDefaults.labelButton;
    buttonCfg.paddings = { 12, 16, 12, 16 };
    auto button = [&](XY position, char32_t const* text, auto callback) {
        auto node = toolbar->Make<xx::LabelButton>();
        node->Init(20, position, { 0, .5f }, 22, text, buttonCfg);
        node->onClicked = callback;
        return node;
    };
    if (editor) {
        dragButton = button({ -614, 374 }, U"节点拖拽", [this] {
            pendingModeChange = true; requestedTextMode = false;
        });
        textButton = button({ -460, 374 }, U"修改文字", [this] {
            pendingModeChange = true; requestedTextMode = true;
        });
        button({ 330, 374 }, U"保存", [this] { Save(); });
        button({ 430, 374 }, U"返回 keymap", [this] { pendingReturn = true; });
        status = toolbar->Make<xx::Label>();
        status->Init(20, { -614, -373 }, { 0, .5f }, 22, colors::hintText);
        BuildLineStyleControls(buttonCfg);
    }
    else {
        button({ 448, 374 }, U"编辑布局", [] { gg.SwitchScene<SceneKeymapEditor>(); });
    }
    SetTextMode(false);
    mouseWasDown = gg.mouse[GLFW_MOUSE_BUTTON_LEFT];
    escapeWasDown = gg.keyboard[GLFW_KEY_ESCAPE];
}

void SceneKeymap::BuildLineStyleControls(xx::LabelButtonDefaults const& buttonCfg) {
    auto& layout = GetKeymapLayout();
    lineWidthSlider = toolbar->Make<xx::Slider>();
    auto sliderCfg = gg.uiDefaults.slider;
    sliderCfg.paddings = { 8, 8, 8, 8 };
    lineWidthSlider->callbackWhenBlockMoving = true;
    lineWidthSlider->valueToString = [](double value) {
        return std::format("{:.1f}px", KeymapMinimumLineWidth
            + value * (KeymapMaximumLineWidth - KeymapMinimumLineWidth));
    };
    lineWidthSlider->Init(20, { -290, 374 }, { 0, .5f }, 38, 62, 170, 68,
        (layout.lineWidth - KeymapMinimumLineWidth) / (KeymapMaximumLineWidth - KeymapMinimumLineWidth), sliderCfg);
    lineWidthSlider->RefCaption().SetText(U"线宽");
    lineWidthSlider->onChanged = [this](double value) {
        GetKeymapLayout().lineWidth = KeymapMinimumLineWidth
            + static_cast<float>(value) * (KeymapMaximumLineWidth - KeymapMinimumLineWidth);
        MarkChanged();
    };
    auto colorButton = toolbar->Make<xx::LabelButton>();
    colorButton->Init(20, { 40, 374 }, { 0, .5f }, 22, U"线条颜色", buttonCfg);
    colorButton->onClicked = [this] { pendingColorDialog = true; };
    lineColorValue = toolbar->Make<xx::Label>();
    lineColorValue->Init(20, { 180, 374 }, { 0, .5f }, 18);
    RefreshLineColorValue();

    // Keep the modal in its own tree: refreshing a hidden ColorPicker can
    // reveal its hex child, so only submit this tree while the dialog is open.
    colorDialog.Emplace()->InitRoot(gg.scale);
    auto blocker = colorDialog->Make<KeymapColorDialogBlocker>();
    blocker->InitDerived<KeymapColorDialogBlocker>(100, {}, { .5f, .5f }, 1, gg.windowSize / gg.scale);
    colorDialogBlocker = blocker;
    colorDialog->Make<xx::Label>()->Init(110, { -258, 176 }, { 0, .5f }, 26).SetText(U"线条颜色");
    colorDialog->Make<xx::Label>()->Init(110, { -258, -177 }, { 0, .5f }, 18, colors::hintText)
        .SetText(U"拖动色板取色，确定后自动保存");
    lineColorPicker = colorDialog->Make<xx::ColorPicker>();
    auto pickerCfg = gg.uiDefaults.colorPicker;
    pickerCfg.background.color = colors::pickerBackground;
    lineColorPicker->fontSize = 18;
    lineColorPicker->callbackWhenDragging = true;
    lineColorPicker->colorToString = [](xx::RGBA8 color) { return xx::ColorPicker::ToHex(color, true); };
    lineColorPicker->Init(110, { -258, -134 }, { 0, 0 }, { 516, 280 }, layout.lineColor, true, pickerCfg);
    lineColorPicker->onChanged = [this](xx::RGBA8 color) {
        if (!colorDialogOpen) return;
        GetKeymapLayout().lineColor = color;
        RefreshLineColorValue();
    };
    auto dialogButton = [&](float x, char32_t const* text, int32_t result) {
        auto node = colorDialog->Make<xx::LabelButton>();
        node->Init(110, { x, -177 }, { 0, .5f }, 22, text, buttonCfg);
        node->onClicked = [this, result] { pendingColorDialogClose = result; };
    };
    dialogButton(80, U"取消", -1);
    dialogButton(182, U"确定", 1);
    colorDialog->SetVisibleRecursive(false);
    colorDialog->SetEnabledRecursive(false);
}

void SceneKeymap::RefreshLineColorValue() {
    lineColorValue->SetText(xx::ColorPicker::ToHex(GetKeymapLayout().lineColor, true));
}

void SceneKeymap::OpenLineColorDialog() {
    FinishDrag();
    if (dirty && !Save()) return;
    gg.SetUIKeyboardHandler({});
    originalLineColor = GetKeymapLayout().lineColor;
    lineColorPicker->SetColor(originalLineColor);
    colorDialogOpen = true;
    hoverEntry = -1;
    colorDialog->SetEnabledRecursive(true);
    colorDialog->SetVisibleRecursive(true);
    colorDialog->FillTransRecursive();
}

void SceneKeymap::CloseLineColorDialog(bool apply) {
    // Read the picker directly so confirming immediately after a drag keeps its last value.
    GetKeymapLayout().lineColor = apply ? lineColorPicker->GetColor() : originalLineColor;
    colorDialogOpen = false;
    auto handler = gg.uiHandler.Lock();
    for (auto node = handler.pointer; node; node = node->parent.TryGetPointer()) {
        if (node != colorDialog.pointer) continue;
        if (handler->IsBaseOf<xx::InteractionNode>()) handler.As<xx::InteractionNode>()->LostFocus();
        gg.uiHandler.Reset();
        break;
    }
    colorDialog->SetVisibleRecursive(false);
    colorDialog->SetEnabledRecursive(false);
    RefreshLineColorValue();
    if (apply && GetKeymapLayout().lineColor != originalLineColor) MarkChanged();
    mouseWasDown = gg.mouse[GLFW_MOUSE_BUTTON_LEFT];
}

void SceneKeymap::RefreshTextNode(size_t index) {
    auto& entry = GetKeymapLayout().entries[index];
    AttachKeymapConnector(entry);
    auto& node = textNodes[index];
    node->Clear();
    node->Init(2, entry.textPos, entry.anchor, 1, GetKeymapTextSize(entry));
    auto lines = GetKeymapTextLines(entry);
    auto lineHeight = GetKeymapTextLineHeight(entry);
    for (size_t i = 0; i < lines.size(); ++i) {
        node->Make<xx::Label>()->Init(2, { 0, node->size.y - i * lineHeight },
            { 0, 1 }, entry.fontSize, entry.color).SetText(lines[i]);
    }
    node->FillTransRecursive();
}

void SceneKeymap::BuildTextNodes() {
    gg.SetUIKeyboardHandler({});
    textNodes.clear();
    inputs.clear();
    canvas->Clear();
    auto inputCfg = gg.uiDefaults.textInput;
    inputCfg.paddings = { 4, 6, 4, 6 };
    auto& entries = GetKeymapLayout().entries;
    for (size_t i = 0; i < entries.size(); ++i) {
        auto& entry = entries[i];
        auto node = canvas->Make<xx::Node>();
        textNodes.push_back(node);
        RefreshTextNode(i);
        if (!textMode) continue;
        node->SetVisibleRecursive(false);
        auto input = canvas->Make<xx::TextInput>();
        inputs.push_back(input);
        auto size = GetKeymapTextSize(entry);
        // Longer values scroll horizontally inside the input at a legible size.
        size = { std::min(1188.f, std::max(110.f, size.x + 12)),
            gg.uiDefaults.font->lineHeight * entry.fontSize / gg.uiDefaults.font->fontSize + 8 };
        auto pos = entry.textPos;
        auto min = pos - size * entry.anchor;
        pos.x += std::max(0.f, -606.f - min.x) - std::max(0.f, min.x + size.x - 606.f);
        input->Init(6, pos, entry.anchor, size, entry.fontSize, inputCfg).SetText(entry.text);
        input->color = entry.color;
        input->onChanged = [this, i](std::string const& value) {
            auto& entry = GetKeymapLayout().entries[i];
            entry.text = xx::StringU8ToU32(value);
            MoveText(entry, {});
            AttachKeymapConnector(entry);
            RefreshTextNode(i);
            textNodes[i]->SetVisibleRecursive(false);
            MarkChanged();
        };
        input->onSubmit = [this](std::string const&) { Save(); };
    }
}

void SceneKeymap::SetTextMode(bool value) {
    FinishDrag();
    if (dirty) Save();
    textMode = value;
    if (dragButton) {
        dragButton->selected = !value;
        textButton->selected = value;
        dragButton->FillTransRecursive();
        textButton->FillTransRecursive();
    }
    BuildTextNodes();
    if (status) status->SetText(value ? U"点击输入框修改文字，自动保存" : U"拖动文字或连线控制点，松开自动保存");
}

void SceneKeymap::MarkChanged() {
    dirty = true;
    saveAt = gg.time + .45f;
    if (status) status->SetText(U"未保存");
}

bool SceneKeymap::Save() {
    auto ok = SaveKeymapLayout();
    dirty = !ok;
    if (status) status->SetText(ok ? U"已保存" : U"保存失败，请重试");
    return ok;
}

void SceneKeymap::FinishDrag() {
    if (dragEntry < 0) return;
    dragEntry = dragPoint = -1;
    if (dirty) Save();
}

void SceneKeymap::Update() {
    if (!editor) return;
    if (pendingColorDialog) {
        pendingColorDialog = false;
        OpenLineColorDialog();
    }
    if (pendingColorDialogClose) {
        if (colorDialogOpen) CloseLineColorDialog(pendingColorDialogClose > 0);
        pendingColorDialogClose = 0;
    }
    if (pendingModeChange) {
        pendingModeChange = false;
        SetTextMode(requestedTextMode);
    }
    auto escape = static_cast<bool>(gg.keyboard[GLFW_KEY_ESCAPE]);
    if (escape && !escapeWasDown) {
        if (colorDialogOpen) CloseLineColorDialog(false);
        else if (gg.GetUIKeyboardHandler()) gg.SetUIKeyboardHandler({});
        else pendingReturn = true;
    }
    escapeWasDown = escape;
    auto saveKey = static_cast<bool>(gg.keyboard[GLFW_KEY_S]);
    if (!colorDialogOpen && saveKey && !saveWasDown
        && (gg.keyboard[GLFW_KEY_LEFT_CONTROL] || gg.keyboard[GLFW_KEY_RIGHT_CONTROL])) Save();
    saveWasDown = saveKey;
    if (colorDialogOpen) {
        mouseWasDown = gg.mouse[GLFW_MOUSE_BUTTON_LEFT];
        return;
    }
    if (pendingReturn) {
        pendingReturn = false;
        FinishDrag();
        if (!dirty || Save()) gg.SwitchScene<SceneKeymap>();
        return;
    }
    if (dirty && dragEntry < 0 && !lineWidthSlider->blockMoving && gg.time >= saveAt) {
        Save();
        saveAt = std::numeric_limits<float>::max();
    }
    auto down = static_cast<bool>(gg.mouse[GLFW_MOUSE_BUTTON_LEFT]);
    auto mouse = gg.mousePos / gg.scale;
    hoverEntry = -1;
    if (lineWidthSlider->blockMoving) {
        mouseWasDown = down;
        return;
    }
    if (!textMode) {
        auto& entries = GetKeymapLayout().entries;
        int32_t point = -1;
        float bestDistance = 11.f * 11.f;
        for (int32_t i = 0; i < static_cast<int32_t>(entries.size()); ++i) {
            auto& entry = entries[i];
            if (!entry.HasVisibleLine()) continue;
            for (int32_t j = 0; j < 3; ++j) {
                auto distance = (entry.points[j] - mouse).Mag2();
                if (distance <= bestDistance) {
                    hoverEntry = i; point = j; bestDistance = distance;
                }
            }
        }
        // Several descriptions can share one controller button. Selecting the
        // text first makes that description's handles win at shared positions.
        if (selectedEntry >= 0 && entries[selectedEntry].HasVisibleLine()) {
            auto const& entry = entries[selectedEntry];
            float distance = 11.f * 11.f;
            for (int32_t j = 0; j < 3; ++j) {
                auto d = (entry.points[j] - mouse).Mag2();
                if (d <= distance) {
                    hoverEntry = selectedEntry; point = j; distance = d;
                }
            }
        }
        if (hoverEntry < 0) {
            for (int32_t i = static_cast<int32_t>(entries.size()) - 1; i >= 0; --i) {
                if (TextHit(entries[i], mouse)) { hoverEntry = i; break; }
            }
        }
        if (down && !mouseWasDown && hoverEntry >= 0 && mouse.y < 345 && mouse.y > -345) {
            dragEntry = hoverEntry; dragPoint = point; lastMouse = mouse;
            selectedEntry = hoverEntry;
            gg.SetUIKeyboardHandler({});
        }
        if (dragEntry >= 0 && down) {
            auto delta = mouse - lastMouse;
            lastMouse = mouse;
            if (delta.Mag2() > 0) {
                auto& entry = entries[dragEntry];
                if (dragPoint < 0 || dragPoint == 2) {
                    MoveText(entry, delta);
                    RefreshTextNode(dragEntry);
                }
                else {
                    auto& p = entry.points[dragPoint];
                    p += delta;
                    p.x = std::clamp(p.x, -606.f, 606.f);
                    p.y = std::clamp(p.y, -338.f, 338.f);
                    AttachKeymapConnector(entry);
                }
                MarkChanged();
            }
        }
        if (!down) FinishDrag();
        if (dragEntry >= 0 || hoverEntry >= 0) gg.uiCursor = gg.uiCursor_hand;
    }
    mouseWasDown = down;
}

void SceneKeymap::Draw() {
    // auto logDrawCall = [previous = gg.drawCall](
    //     std::source_location location = std::source_location::current()) mutable {
    //     auto current = gg.drawCall;
    //     if (previous <= 1 && current > 1) {
    //         std::println("{}:{} drawCall={} -> {}", location.file_name(), location.line(), previous, current);
    //         std::cout.flush();
    //     }
    //     previous = current;
    // };

    DrawKeymapDecorations(editor && !textMode);
    //logDrawCall();
    if (editor && !textMode && !colorDialogOpen && selectedEntry >= 0) {
        auto const& entry = GetKeymapLayout().entries[selectedEntry];
        if (entry.HasVisibleLine()) {
            for (auto p : entry.points) {
                Rect(p, { 14, 14 }, colors::selectedNode);
                //logDrawCall();
                Rect(p, { 6, 6 }, keymapColors::panel);
                //logDrawCall();
            }
        }
    }
    if (editor && !textMode && hoverEntry >= 0) {
        auto& entry = GetKeymapLayout().entries[hoverEntry];
        auto size = GetKeymapTextSize(entry) + XY{ 8, 6 };
        Rect(TextMin(entry) + GetKeymapTextSize(entry) * .5f, size, colors::textHover);
        //logDrawCall();
    }
    gg.DrawNode(ui);
    //logDrawCall();
    if (colorDialogOpen) {
        gg.DrawNode(colorDialog);
        //logDrawCall();
    }
}

void SceneKeymap::OnResize(bool) {
    FinishDrag();
    if (colorDialogBlocker) colorDialogBlocker->size = gg.windowSize / gg.scale;
    if (ui) ui->Resize(gg.scale);
    if (colorDialog) colorDialog->Resize(gg.scale);
    mouseWasDown = gg.mouse[GLFW_MOUSE_BUTTON_LEFT];
}

void SceneKeymap::OnFocus(bool focused_) {
    if (!focused_) {
        FinishDrag();
        if (dirty) Save();
        mouseWasDown = false;
    }
}
