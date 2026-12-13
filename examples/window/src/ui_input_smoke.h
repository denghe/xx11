#pragma once
#include "textinput_smoke.h"
#include "dropdownlist2_smoke.h"
#include "logview_smoke.h"
#include "window_smoke.h"
#include "taskbar_smoke.h"
#include "hover_cache_smoke.h"
#include "layout_update_smoke.h"

namespace ui_input_smoke {

    template<typename Control>
    struct LayoutProbe : Control {
        int layoutCalls{};
        bool focusedAtLayout{};

        void ApplyLayout() override {
            ++layoutCalls;
            focusedAtLayout = this->focused;
            Control::ApplyLayout();
        }
    };

    struct DerivedLabelButton : xx::LabelButton {
        static constexpr uint32_t cTypeId{ 0x00111111 };
    };

    struct SkinSetterNode : xx::Node {
        int setSkinCalls{};

        void SetSkin(xx::Shared<xx::Skin> skin_) override {
            ++setSkinCalls;
            Node::SetSkin(std::move(skin_));
        }
    };

    inline int Run(xx::GameBase& game) {
        auto originalSkin = game.defaultSkin;
        auto skin = xx::MakeShared<xx::Skin>();
        game.defaultSkin = skin;
        game.uiGrid.Init(64, 128);
        for (auto& button : game.mouse) button.globalTime = &game.time;
        auto root = xx::MakeShared<xx::Node>();
        root->InitRoot(1);
        auto makeButton = [&](int z, float y) {
            auto button = root->Make<xx::Button>();
            button->Init(z, { 0, y }, { 0.5f, 0.5f }, { 200, 88 });
            return button;
        };
        auto low = makeButton(2, 60);
        auto middle = makeButton(3, 0);
        auto high = makeButton(4, -60);
        auto owns = [&](xx::Node* node) { return game.uiHandler.TryGetPointer() == node; };
        auto reset = [&] {
            for (auto& button : game.mouse) button.Release();
            low->LostFocus();
            middle->LostFocus();
            high->LostFocus();
            game.uiHandler.Reset();
            game.HandleMouseMove({ 500, 300 });
        };
        int checks{}, failures{};
        auto check = [&](bool passed, std::string_view name) {
            ++checks;
            if (!passed) ++failures;
            std::println(std::cout, "{}: {}", passed ? "PASS" : "FAIL", name);
            std::cout.flush();
        };

        {
            auto acceptsAABB = [&](xx::FromTo<xx::XY> aabb) { return game.uiGrid.TryLimitAABB(aabb); };
            check(!acceptsAABB({ { 10, 10 }, { 10, 20 } })
                && !acceptsAABB({ { 10, 10 }, { 20, 10 } })
                && !acceptsAABB({ { 10, 10 }, { 10, 10 } }),
                "UI grid rejects zero-width, zero-height, and point bounds");
            auto gridMax = game.uiGrid.worldSize - 1.f;
            check(!acceptsAABB({ { -10, 10 }, { 1, 20 } })
                && !acceptsAABB({ { gridMax.x, 10 }, { game.uiGrid.worldSize.x + 10, 20 } })
                && !acceptsAABB({ { 10, -10 }, { 20, 1 } })
                && !acceptsAABB({ { 10, gridMax.y }, { 20, game.uiGrid.worldSize.y + 10 } }),
                "UI grid rejects bounds clipped to zero area at each edge");
            xx::FromTo<xx::XY> inside{ { 10, 20 }, { 30, 40 } };
            check(game.uiGrid.TryLimitAABB(inside) && inside.from == xx::XY{ 10, 20 } && inside.to == xx::XY{ 30, 40 },
                "UI grid preserves positive bounds inside the grid");
            xx::FromTo<xx::XY> clipped{ { -10, -10 }, { 20, 30 } };
            check(game.uiGrid.TryLimitAABB(clipped) && clipped.from == xx::XY{ 1, 1 } && clipped.to == xx::XY{ 20, 30 },
                "UI grid accepts positive area remaining after clipping");
            auto probe = root->Make<xx::MouseEventHandlerNode>();
            probe->InitDerived<xx::MouseEventHandlerNode>(0, { -500, -500 }, 0, 1, {});
            check(probe->indexAtUiGrid == -1, "zero-sized input node skips grid registration");
            probe->size = { 20, 10 };
            probe->FillTrans();
            check(probe->indexAtUiGrid != -1, "input node registers when resized to positive dimensions");
            probe->size.x = 0;
            probe->FillTrans();
            check(probe->indexAtUiGrid == -1, "input node leaves the grid when resized to zero width");
        }

        {
            auto overlay = xx::MakeShared<xx::Node>();
            overlay->InitRoot(1);
            auto panel = overlay->Make<xx::ConsolePanel>();
            panel->InitDerived<xx::ConsolePanel>(1000001, { 0, 60 }, { 0.5f, 0.5f }, 1, { 200, 88 });
            int clicks{};
            auto previousOnClicked = std::move(low->onClicked);
            low->onClicked = [&] { ++clicks; };
            auto click = [&] {
                game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
                game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            };

            reset();
            game.HandleMouseMove({ 0, 60 });
            click();
            check(!owns(low) && !low->focused && clicks == 0,
                "visible console panel blocks underlying button hover and clicks");

            // Hide without refreshing transforms: the panel retains its old hit bounds.
            overlay->SetVisibleRecursive(false);
            game.HandleMouseMove({ 0, 60 });
            check(owns(low) && low->focused,
                "hiding console panel immediately restores underlying button hover");
            click();
            check(clicks == 1,
                "hiding console panel immediately restores underlying button clicks");

            reset();
            overlay->SetVisibleRecursive(true);
            game.HandleMouseMove({ 0, 60 });
            click();
            check(!owns(low) && !low->focused && clicks == 1,
                "showing retained console panel restores mouse blocking");

            overlay->SetVisibleRecursive(false);
            overlay->Resize(0.8f);
            game.HandleMouseMove({ 0, 60 });
            check(owns(low) && low->focused,
                "resizing hidden console panel preserves underlying button hover");
            click();
            check(clicks == 2,
                "resizing hidden console panel preserves underlying button clicks");
            reset();
            low->onClicked = std::move(previousOnClicked);
        }

        check(root->skin == skin && low->skin == skin && middle->skin == skin && high->skin == skin,
            "nodes capture the default skin during construction");
        low->SetFocus();
        check(low->focused && owns(low), "SetFocus captures input for the focused button");
        low->LostFocus();
        check(!low->focused && !game.uiHandler, "LostFocus clears focus and releases input");

        auto replacementSkin = xx::MakeShared<xx::Skin>();
        game.defaultSkin = replacementSkin;
        {
            auto setterNode = xx::MakeShared<SkinSetterNode>();
            check(setterNode->skin == replacementSkin && setterNode->setSkinCalls == 0,
                "node construction captures the default skin without calling derived overrides");
            xx::Node* node = setterNode.pointer;
            node->SetSkin(skin);
            check(setterNode->skin == skin && setterNode->setSkinCalls == 1,
                "SetSkin dispatches virtually through Node and retains an explicit skin");
            node->SetSkin();
            check(setterNode->skin == replacementSkin && setterNode->setSkinCalls == 2,
                "SetSkin with no argument dispatches virtually and restores the current default skin");
        }
        low->SetFocus();
        low->LostFocus();
        check(low->skin == skin, "existing controls retain their skin across focus changes after replacing the default");
        {
            auto newButton = root->Make<xx::Button>();
            newButton->InitDerived<xx::Button>(0, { -500, -500 }, 0, 1, {});
            check(newButton->skin == replacementSkin && root->skin == skin,
                "new nodes capture the replacement default independently of their parent's skin");
        }
        low->SetSkin(replacementSkin);
        low->SetFocus();
        low->LostFocus();
        check(low->skin == replacementSkin && middle->skin == skin && high->skin == skin,
            "setting one button's skin leaves its siblings unchanged");
        low->SetSkin(skin);

        // InitDerived can refresh transforms before a composite control creates its children.
        auto checkLayout = [&]<typename T>(std::string_view name) {
            auto control = xx::MakeShared<LayoutProbe<T>>();
            control->typeId = T::cTypeId;
            control->template InitDerived<T>();
            xx::Node* node = control.pointer;
            node->FillTrans();
            check(control->layoutCalls == 2 && control->children.Empty() && !control->focusedAtLayout,
                std::format("{} dispatches layout through Node before child initialization", name));
            xx::InteractionNode* interaction = control.pointer;
            interaction->SetFocus();
            check(owns(interaction) && control->layoutCalls == 3 && control->focusedAtLayout,
                std::format("{} applies layout once after gaining focus", name));
            interaction->LostFocus();
            check(!game.uiHandler && control->layoutCalls == 4 && !control->focusedAtLayout,
                std::format("{} applies layout once after losing focus", name));
        };
        checkLayout.operator()<xx::LabelButton>("LabelButton");
        checkLayout.operator()<xx::Link>("Link");
        checkLayout.operator()<xx::ImageButton>("ImageButton");
        checkLayout.operator()<xx::ImageLabelButton>("ImageLabelButton");
        checkLayout.operator()<xx::CheckBox>("CheckBox");
        checkLayout.operator()<xx::DropDownList>("DropDownList");
        checkLayout.operator()<xx::DropDownList2>("DropDownList2");
        checkLayout.operator()<xx::Slider>("Slider");
        checkLayout.operator()<DerivedLabelButton>("derived LabelButton");
        game.defaultSkin = skin;

        game.HandleMouseMove({ 0, 60 });
        check(owns(low), "lower button receives exclusive hover");
        game.HandleMouseMove({ 0, 30 });
        check(owns(middle) && middle->focused && !low->focused, "z3 replaces z2 in their overlap");
        low->Update();
        check(owns(middle), "old button update does not clear new hover");
        game.HandleMouseMove({ 0, -30 });
        check(owns(high) && high->focused && !middle->focused, "z4 replaces z3 in their overlap");
        game.HandleMouseMove({ 0, -60 });
        game.HandleMouseMove({ 0, -30 });
        check(owns(high) && !middle->focused, "lower z cannot replace higher z in overlap");
        game.HandleMouseMove({ 0, 0 });
        high->Update();
        game.HandleMouseMove({ 0, 0 });
        check(owns(middle) && !high->focused, "hover recovers after leaving the higher button");

        for (int button = 0; button <= GLFW_MOUSE_BUTTON_LAST; ++button) {
            reset();
            game.HandleMouseMove({ 0, 60 });
            game.mouse[button].Press();
            game.HandleMouseMove({ 0, 30 });
            if (button == GLFW_MOUSE_BUTTON_LEFT) {
                check(owns(low) && low->focused && !middle->focused,
                    "held left mouse button prevents hover takeover");
            }
            else {
                check(owns(middle) && middle->focused && !low->focused,
                    std::format("held non-left mouse button {} allows hover takeover", button));
            }
            game.mouse[button].Release();
            game.HandleMouseMove({ 0, 30 });
            check(owns(middle) && middle->focused && !low->focused,
                std::format("higher button owns hover after releasing mouse button {}", button));
        }

        reset();
        game.HandleMouseMove({ 0, 60 });
        game.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP].Press();
        game.HandleMouseMove({ 0, 30 });
        check(owns(middle), "wheel pseudo-button does not block hover takeover");
        game.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP].Release();

        reset();
        game.HandleMouseMove({ 0, 60 });
        middle->enabled = false;
        game.HandleMouseMove({ 0, 30 });
        check(owns(low) && !middle->focused, "disabled higher button does not take hover");
        middle->enabled = true;
        middle->z = low->z;
        game.HandleMouseMove({ 0, 30 });
        check(owns(low), "equal z preserves the existing hover");
        middle->z = 3;

        auto clip = root->Make<xx::Node>();
        clip->Init(0, { -100, -100 }, 0, 1, { 200, 300 });
        reset();
        low->scissor = clip;
        game.HandleMouseMove({ 0, 60 });
        game.HandleMouseMove({ 0, 30 });
        check(owns(low) && !middle->focused, "scissored old button keeps its handler");
        low->scissor.Reset();
        reset();
        middle->scissor = clip;
        game.HandleMouseMove({ 0, 60 });
        game.HandleMouseMove({ 0, 30 });
        check(owns(low) && !middle->focused, "scissored target does not take ordinary hover");
        middle->scissor.Reset();

        reset();
        auto slider = root->Make<xx::Slider>();
        slider->InitDerived<xx::Slider>(1, { 300, 0 }, 0, 1, { 100, 100 });
        slider->focused = true;
        slider->blockMoving = true;
        slider->valueBak = 0.25;
        slider->value = 0.75;
        int sliderChanges{};
        slider->onChanged = [&](double) { ++sliderChanges; };
        slider->SetToUIHandler(true);
        game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
        game.HandleMouseMove({ 0, 0 });
        check(owns(slider) && !middle->focused, "active slider capture is preserved");
        game.mouse[GLFW_MOUSE_BUTTON_LEFT].Release();
        game.HandleMouseMove({ 0, 0 });
        check(owns(slider), "slider retains capture until release cleanup runs");
        slider->Update();
        check(!game.uiHandler && !slider->blockMoving && sliderChanges == 1,
            "slider release clears drag and submits its final value");
        game.HandleMouseMove({ 0, 0 });
        check(owns(middle), "button can hover after slider release cleanup");

        reset();
        {
            auto previousSkin = game.defaultSkin;
            auto hoverSkin = xx::MakeShared<xx::Skin>();
            auto font = xx::MakeShared<xx::BMFont>();
            font->charArray.fill({});
            font->fontSize = font->lineHeight = 32;
            auto& cfg = hoverSkin->slider;
            cfg.font = font;
            cfg.paddings = { 20, 40, 20, 40 };
            for (auto* appearance : { &cfg.background, &cfg.bar, &cfg.block }) {
                appearance->frame.uvRect = { 0, 0, 16, 16 };
                appearance->textureScale = { 3, 3 };
                appearance->center = { 2, 2, 2, 2 };
                appearance->color = xx::RGBA8_White;
            }
            cfg.onStateChanged = [](xx::Slider& s, xx::UIState state) {
                s.RefBackground().s9.color = state == xx::UIState::Disabled ? xx::RGBA8_Blue
                    : state == xx::UIState::Highlight ? xx::RGBA8_Green : xx::RGBA8_Red;
            };
            game.defaultSkin = hoverSkin;
            auto hoverRoot = xx::MakeShared<xx::Node>();
            hoverRoot->InitRoot(1);
            auto previousUpdates = std::move(game.uiAutoUpdates);
            auto hoveredSlider = hoverRoot->Make<xx::Slider>();
            hoveredSlider->Init(20, { 600, 100 }, 0, 80, 20, 160, 20, 0.25);
            int changes{};
            hoveredSlider->onChanged = [&](double) { ++changes; };
            auto normal = [&] { return hoveredSlider->RefBackground().s9.color == xx::RGBA8_Red; };
            auto highlighted = [&] { return hoveredSlider->RefBackground().s9.color == xx::RGBA8_Green; };
            auto scheduled = [&] {
                int count{};
                for (auto& slot : game.uiAutoUpdates) if (slot.TryGetPointer() == hoveredSlider.pointer) ++count;
                return count;
            };

            cfg.onStateChanged = nullptr;
            check(scheduled() == 0 && normal(), "idle slider applies its default callback once without scheduling updates");
            game.HandleMouseMove({ 650, 140 });
            game.HandleMouseMove({ 655, 140 });
            game.UpdateUI();
            game.UpdateUI();
            check(scheduled() == 1 && owns(hoveredSlider) && hoveredSlider->focused && highlighted()
                && !hoveredSlider->blockMoving && hoveredSlider->value == 0.25 && changes == 0,
                "slider hover schedules one update and uses the copied callback without changing the value");
            game.HandleMouseMove({ 950, 50 });
            game.UpdateUI();
            check(scheduled() == 0 && !owns(hoveredSlider) && !hoveredSlider->focused && normal() && changes == 0,
                "slider mouse leave unregisters updates and restores normal appearance without a click");

            // Press directly, without a preceding hover event.
            game.mousePos = { 650, 140 };
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            check(scheduled() == 1 && hoveredSlider->blockMoving,
                "pressing a slider without prior hover registers its drag for updates");
            game.UpdateUI();
            game.HandleMouseMove({ 950, 50 });
            game.UpdateUI();
            check(scheduled() == 1 && owns(hoveredSlider) && hoveredSlider->focused && highlighted()
                && hoveredSlider->blockMoving && hoveredSlider->value == 1 && changes == 0,
                "slider drag outside its bounds retains capture and highlight until release");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.UpdateUI();
            game.UpdateUI();
            check(scheduled() == 0 && !owns(hoveredSlider) && !hoveredSlider->focused && normal()
                && !hoveredSlider->blockMoving && changes == 1,
                "slider release outside unregisters updates, restores normal appearance and commits exactly once");

            game.HandleMouseMove({ 650, 140 });
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.UpdateUI();
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.UpdateUI();
            game.UpdateUI();
            check(scheduled() == 1 && owns(hoveredSlider) && hoveredSlider->focused && highlighted()
                && !hoveredSlider->blockMoving && changes == 2,
                "slider release inside commits exactly once and keeps ordinary hover highlighted");

            hoveredSlider->callbackWhenBlockMoving = true;
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.UpdateUI();
            auto beforeLive = changes;
            game.HandleMouseMove({ 740, 140 });
            game.UpdateUI();
            auto liveValue = hoveredSlider->value;
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.UpdateUI();
            check(changes == beforeLive + 1 && liveValue > 0.7 && hoveredSlider->focused
                && !hoveredSlider->blockMoving && highlighted(),
                "slider live drag callback is not repeated when releasing into hover");

            hoveredSlider->SetEnabledRecursive(false);
            hoveredSlider->FillTransRecursive();
            game.UpdateUI();
            game.HandleMouseMove({ 650, 140 });
            check(scheduled() == 0 && !hoveredSlider->focused && !owns(hoveredSlider)
                && hoveredSlider->RefBackground().s9.color == xx::RGBA8_Blue,
                "disabled slider releases hover and stays disabled after focus loss");
            hoveredSlider->SetEnabledRecursive(true);
            hoveredSlider->FillTransRecursive();
            check(normal() && scheduled() == 0, "re-enabling an idle slider restores its normal appearance immediately");
            game.HandleMouseMove({ 650, 140 });
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            auto captured = hoveredSlider->blockMoving && owns(hoveredSlider);
            hoveredSlider->SetEnabledRecursive(false);
            hoveredSlider->FillTransRecursive();
            game.UpdateUI();
            check(captured && scheduled() == 0 && !hoveredSlider->blockMoving && !owns(hoveredSlider)
                && hoveredSlider->RefBackground().s9.color == xx::RGBA8_Blue,
                "disabling a captured slider ends the drag and preserves its disabled appearance");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            hoveredSlider->SetEnabledRecursive(true);
            hoveredSlider->FillTransRecursive();
            game.HandleMouseMove({ 650, 140 });
            hoveredSlider->SetVisibleRecursive(false);
            game.UpdateUI();
            game.HandleMouseMove({ 650, 140 });
            check(scheduled() == 0 && !hoveredSlider->focused && !owns(hoveredSlider) && normal(),
                "hidden slider releases its hover and cannot highlight again");
            hoveredSlider->SetVisibleRecursive(true);

            auto lowerButton = hoverRoot->Make<xx::Button>();
            lowerButton->Init(19, { 620, 120 }, 0, { 200, 80 });
            auto higherButton = hoverRoot->Make<xx::Button>();
            higherButton->Init(21, { 700, 140 }, 0, { 200, 80 });
            game.HandleMouseMove({ 810, 130 });
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
            game.HandleMouseMove({ 650, 130 });
            check(owns(lowerButton) && !hoveredSlider->focused && normal(),
                "slider hover does not steal another control's held mouse capture");
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Release();
            game.HandleMouseMove({ 650, 130 });
            check(owns(hoveredSlider) && hoveredSlider->focused && !lowerButton->focused && highlighted(),
                "higher slider takes ordinary hover from an overlapping lower button");
            game.HandleMouseMove({ 750, 160 });
            game.UpdateUI();
            check(scheduled() == 0 && owns(higherButton) && !hoveredSlider->focused && higherButton->focused && normal(),
                "higher button takes ordinary hover from an overlapping lower slider");
            game.HandleMouseMove({ 950, 50 });
            game.UpdateUI();
            game.HandleMouseMove({ 650, 130 });
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseMove({ 750, 160 });
            game.UpdateUI();
            check(owns(hoveredSlider) && hoveredSlider->blockMoving && hoveredSlider->focused
                && !higherButton->focused && highlighted(),
                "higher overlapping button cannot steal an active slider drag");
            game.HandleMouseMove({ 950, 50 });
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.UpdateUI();
            game.uiHandler.Reset();
            game.uiAutoUpdates = std::move(previousUpdates);
            game.defaultSkin = std::move(previousSkin);
        }

        reset();
        auto scroll = root->Make<xx::ScrollView>();
        scroll->InitDerived<xx::ScrollView>(1, { 300, 0 }, 0, 1, { 100, 100 });
        scroll->SetToUIHandler(true);
        game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
        game.HandleMouseMove({ 0, 0 });
        check(owns(scroll) && !middle->focused, "scroll capture is preserved outside its bounds");
        game.mouse[GLFW_MOUSE_BUTTON_LEFT].Release();
        game.HandleMouseMove({ 0, 0 });
        check(owns(scroll), "scroll retains capture until its release update");
        scroll->Update();
        check(!game.uiHandler, "scroll release cleanup still runs");

        {
            auto keyboardRoot = xx::MakeShared<xx::Node>();
            keyboardRoot->InitRoot(1);
            auto first = keyboardRoot->Make<xx::ScrollView>();
            first->Init(10, {}, {}, 1, { 100, 100 }, { 100, 400 });
            auto second = keyboardRoot->Make<xx::ScrollView>();
            second->Init(11, { 200, 0 }, {}, 1, { 100, 100 }, { 100, 400 });
            game.uiHandler.Reset();
            game.HandleMouseMove(first->trans()({ 50, 50 }));
            first->Update();
            game.HandleKey(GLFW_KEY_PAGE_DOWN, GLFW_PRESS, 0);
            auto firstPaged = std::abs(first->children[0]->position.y - (first->basePos.y + first->dragLimit.y + 100.f)) < 0.001f;
            game.HandleKey(GLFW_KEY_PAGE_UP, GLFW_PRESS, 0);
            auto firstReturned = std::abs(first->children[0]->position.y - (first->basePos.y + first->dragLimit.y)) < 0.001f;
            game.HandleKey(GLFW_KEY_END, GLFW_PRESS, 0);
            auto firstAtEnd = std::abs(first->children[0]->position.y - first->basePos.y) < 0.001f;
            game.HandleKey(GLFW_KEY_HOME, GLFW_PRESS, 0);
            auto firstAtHome = std::abs(first->children[0]->position.y - (first->basePos.y + first->dragLimit.y)) < 0.001f;
            game.HandleMouseMove(second->trans()({ 50, 50 }));
            second->Update();
            game.HandleKey(GLFW_KEY_END, GLFW_PRESS, 0);
            check(firstPaged && firstReturned && firstAtEnd && firstAtHome
                && std::abs(first->children[0]->position.y - (first->basePos.y + first->dragLimit.y)) < 0.001f
                && std::abs(second->children[0]->position.y - second->basePos.y) < 0.001f,
                "ScrollView shortcuts follow the hovered view without a click");

            auto textInput = keyboardRoot->Make<xx::TextInput>();
            textInput->Init(20, { 400, 0 }, {}, { 120, 40 }, 18);
            textInput->SetFocus();
            game.HandleMouseMove(first->trans()({ 50, 50 }));
            first->Update();
            auto textInputKeepsFocus = game.GetUIKeyboardHandler().pointer == textInput.pointer && textInput->focused;
            game.HandleKey(GLFW_KEY_PAGE_DOWN, GLFW_PRESS, 0);
            check(textInputKeepsFocus
                && std::abs(first->children[0]->position.y - (first->basePos.y + first->dragLimit.y)) < 0.001f,
                "ScrollView hover shortcuts preserve TextInput keyboard focus");
            game.SetUIKeyboardHandler({});
            game.uiHandler.Reset();
            keyboardRoot->Clear();
        }

        reset();
        int lowClicks{}, middleClicks{}, highClicks{};
        low->onClicked = [&] { ++lowClicks; };
        middle->onClicked = [&] { ++middleClicks; };
        high->onClicked = [&] { ++highClicks; };
        game.HandleMouseMove({ 0, 60 });
        game.HandleMouseMove({ 0, 30 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        check(middleClicks == 1 && lowClicks == 0 && highClicks == 0,
            "click in z2/z3 overlap reaches only z3");
        game.HandleMouseMove({ 0, 0 });
        game.HandleMouseMove({ 0, -30 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        check(highClicks == 1 && middleClicks == 1 && lowClicks == 0,
            "click in z3/z4 overlap reaches only z4");

        reset();
        game.uiAutoUpdates.Clear();
        {
            auto previousSkin = game.defaultSkin;
            auto scrollbarSkin = xx::MakeShared<xx::Skin>();
            auto& testScrollbar = scrollbarSkin->scrollView.normal;
            testScrollbar.scrollBarWidth = testScrollbar.scrollBarHeight = 12.f;
            testScrollbar.scrollBarHorizontalAlpha = testScrollbar.scrollBarVerticalAlpha = 1.f;
            for (auto* appearance : { &testScrollbar.scrollBarTrack, &testScrollbar.scrollBarThumb }) {
                appearance->frame.uvRect = { 0, 0, 16, 16 };
                appearance->textureScale = { 3, 3 };
                appearance->center = { 2, 2, 2, 2 };
                appearance->color = xx::RGBA8_White;
            }
            testScrollbar.scrollBarColorplus = 0.35f;
            scrollbarSkin->scrollView.highlight = scrollbarSkin->scrollView.dark = scrollbarSkin->scrollView.normal;
            scrollbarSkin->scrollView.highlight.scrollBarColorplus = 1.f;
            scrollbarSkin->scrollView.dark.scrollBarColorplus = 0.175f;
            game.defaultSkin = scrollbarSkin;
            auto scrollbarRoot = xx::MakeShared<xx::Node>();
            scrollbarRoot->InitRoot({ 1.25f, 0.75f });
            auto view = scrollbarRoot->Make<xx::ScrollView>();
            view->Init(20, { 180, -160 }, 0, { 1.6f, 1.4f }, { 180, 140 }, { 540, 420 });
            auto almostEqual = [](float a, float b) { return std::abs(a - b) < 0.05f; };
            auto shown = [&](int axis) {
                auto bar = view->scrollBars[axis].TryGetPointer();
                return bar && bar->visible;
            };
            auto registered = [&](int axis) {
                auto bar = view->scrollBars[axis].TryGetPointer();
                return bar && bar->indexAtUiGrid != -1;
            };
            auto tick = [&] {
                view->Update();
                for (auto& weak : view->scrollBars) {
                    if (auto bar = weak.TryGetPointer()) bar->Update();
                }
            };
            auto moveOnBar = [&](xx::ScrollView::ScrollBar& bar, xx::XY local) {
                game.HandleMouseMove(bar.trans()(local));
                tick();
            };
            auto pressThumb = [&](xx::ScrollView::ScrollBar& bar) {
                tick();
                xx::XY local = bar.vertical
                    ? xx::XY{ bar.size.x * 0.5f, bar.thumbOffset + bar.thumbLength * 0.5f }
                    : xx::XY{ bar.thumbOffset + bar.thumbLength * 0.5f, bar.size.y * 0.5f };
                game.HandleMouseMove(bar.trans()(local));
                game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
                tick();
            };
            auto releaseDrag = [&] {
                game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
                tick();
            };
            check(!shown(0) && !shown(1), "scrollbars are opt-in on both axes");
            check(view->scrollBarWidth < 0.f && view->scrollBarHeight < 0.f
                && view->scrollBarAlpha[0] < 0.f && view->scrollBarAlpha[1] < 0.f
                && view->skin == scrollbarSkin
                && view->skin->scrollView.normal.scrollBarWidth == 12.f && view->skin->scrollView.normal.scrollBarHeight == 12.f
                && view->skin->scrollView.normal.scrollBarHorizontalAlpha == 1.f && view->skin->scrollView.normal.scrollBarVerticalAlpha == 1.f,
                "scrollbar dimensions and opacity begin unset with defaults supplied by the view skin");
            check(&view->SetHorizontalScrollBarAlpha(0.4f) == view.pointer
                && &view->SetVerticalScrollBarAlpha(0.7f) == view.pointer
                && !view->scrollBars[0] && !view->scrollBars[1],
                "opacity setters are chainable and can configure bars before enabling them");
            check(&view->SetHorizontalScrollBarEnabled() == view.pointer && shown(0) && !shown(1)
                && registered(0) && !registered(1),
                "horizontal scrollbar can be enabled independently");
            check(&view->SetVerticalScrollBarEnabled() == view.pointer && shown(0) && shown(1)
                && registered(0) && registered(1),
                "vertical scrollbar can be enabled independently");
            auto horizontal = view->scrollBars[0].Lock();
            auto vertical = view->scrollBars[1].Lock();
            check(!horizontal->vertical && vertical->vertical
                && horizontal->children.len == 2 && vertical->children.len == 2
                && almostEqual(horizontal->size.y, 12.f) && almostEqual(vertical->size.x, 12.f),
                "both scrollbars use the skin thickness and contain a track and a separate thumb");
            check(horizontal->position.x + horizontal->size.x <= vertical->position.x + 0.05f
                && vertical->position.y >= horizontal->position.y + horizontal->size.y - 0.05f,
                "horizontal and vertical scrollbar tracks leave their shared corner clear");
            auto alphaIs = [](xx::ScrollView::ScrollBar& bar, float alpha) {
                if (std::abs(bar.alpha - alpha) > 0.001f) return false;
                for (auto* part : { &bar.RefTrack(), &bar.RefThumb() }) {
                    auto expected = static_cast<uint8_t>(part->s9.color.a * alpha);
                    if (std::abs(part->alpha - alpha) > 0.001f) return false;
                    for (auto const& q : part->s9.cachedQuads) {
                        if (std::abs(int(q.color.a) - int(expected)) > 1) return false;
                    }
                }
                return true;
            };
            check(alphaIs(*horizontal, 0.4f) && alphaIs(*vertical, 0.7f),
                "new scrollbar tracks and thumbs use their independently configured opacity");
            view->SetHorizontalScrollBarAlpha(0.25f);
            check(alphaIs(*horizontal, 0.25f) && alphaIs(*vertical, 0.7f)
                && view->alpha == 1.f && view->children[0]->alpha == 1.f,
                "changing horizontal opacity immediately updates only that bar without fading content");
            auto originalTrackAlpha = scrollbarSkin->scrollView.normal.scrollBarTrack.color.a;
            auto originalThumbAlpha = scrollbarSkin->scrollView.normal.scrollBarThumb.color.a;
            scrollbarSkin->scrollView.normal.scrollBarTrack.color.a = 192;
            scrollbarSkin->scrollView.normal.scrollBarThumb.color.a = 160;
            view->SetVerticalScrollBarAlpha(0.75f);
            scrollbarRoot->SetAlphaRecursive(0.8f);
            scrollbarRoot->FillTransRecursive();
            auto recursiveBarStateUpdated = alphaIs(*horizontal, 0.2f) && alphaIs(*vertical, 0.6f);
            horizontal->Update();
            vertical->Update();
            tick();
            for (int i = 0; i < 3; ++i) {
                tick();
                recursiveBarStateUpdated = recursiveBarStateUpdated && !view->scrollBarsDirty
                    && alphaIs(*horizontal, 0.2f) && alphaIs(*vertical, 0.6f);
            }
            check(recursiveBarStateUpdated && alphaIs(*horizontal, 0.2f) && alphaIs(*vertical, 0.6f)
                && view->children[0]->alpha == 0.8f,
                "explicit recursive refresh applies scrollbar opacity and survives bar-first updates");
            moveOnBar(*horizontal, horizontal->size * 0.5f);
            check(horizontal->focused && alphaIs(*horizontal, 0.2f) && alphaIs(*vertical, 0.6f),
                "hover highlighting preserves configured scrollbar opacity");
            pressThumb(*horizontal);
            moveOnBar(*horizontal, { horizontal->size.x + 100, -100 });
            check(owns(horizontal) && horizontal->dragging
                && alphaIs(*horizontal, 0.2f) && alphaIs(*vertical, 0.6f),
                "scrolling and dragging outside the track preserve both scrollbar opacities");
            releaseDrag();
            view->SetHorizontalScrollBarEnabled(false).SetVerticalScrollBarEnabled(false);
            view->SetHorizontalScrollBarAlpha(0.6f).SetVerticalScrollBarAlpha(0.2f);
            view->SetHorizontalScrollBarEnabled().SetVerticalScrollBarEnabled();
            check(alphaIs(*horizontal, 0.48f) && alphaIs(*vertical, 0.16f),
                "opacity configured while disabled is retained when both bars are reenabled");
            view->InitContentSize({ 100, 80 });
            view->InitContentSize({ 540, 420 });
            check(shown(0) && shown(1) && alphaIs(*horizontal, 0.48f) && alphaIs(*vertical, 0.16f),
                "scrollbar opacity survives hiding and reappearing as content size changes");
            view->SetHorizontalScrollBarAlpha(-1.f).SetVerticalScrollBarAlpha(2.f);
            check(view->scrollBarAlpha[0] == 0.f && view->scrollBarAlpha[1] == 1.f
                && alphaIs(*horizontal, 0.f) && alphaIs(*vertical, 0.8f)
                && registered(0) && registered(1),
                "opacity clamps to transparent or opaque without disabling scrollbar input");
            scrollbarSkin->scrollView.normal.scrollBarTrack.color.a = originalTrackAlpha;
            scrollbarSkin->scrollView.normal.scrollBarThumb.color.a = originalThumbAlpha;
            scrollbarRoot->SetAlphaRecursive(1.f);
            scrollbarRoot->FillTransRecursive();
            view->SetHorizontalScrollBarAlpha(1.f).SetVerticalScrollBarAlpha(1.f);
            auto brightnessIs = [&](xx::ScrollView::ScrollBar& bar, float brightness) {
                return almostEqual(bar.RefTrack().s9.colorplus, brightness)
                    && almostEqual(bar.RefThumb().s9.colorplus, brightness);
            };
            auto leaveBars = [&] {
                game.HandleMouseMove(view->trans()({ -20, -20 }));
                tick();
            };
            {
                auto originalStates = scrollbarSkin->scrollView;
                leaveBars();
                for (auto* state : { &scrollbarSkin->scrollView.normal, &scrollbarSkin->scrollView.highlight,
                    &scrollbarSkin->scrollView.dark }) {
                    for (auto* appearance : { &state->background, &state->scrollBarTrack, &state->scrollBarThumb }) {
                        appearance->borderFrame.uvRect = { 41, 43, 48, 48 };
                        appearance->borderColor = { 80, 120, 160, 100 };
                    }
                }
                scrollbarSkin->scrollView.highlight.scrollBarThumb.borderColor = xx::RGBA8_Green;
                view->FillTransRecursive();
                auto borderApplied = view->RefBackground().s9.borderFrame.uvRect.x == 41
                    && view->RefBackground().s9.borderColor == xx::RGBA8{ 80, 120, 160, 100 };
                for (auto* bar : { horizontal.pointer, vertical.pointer }) {
                    borderApplied = borderApplied && bar->RefTrack().s9.borderFrame.uvRect.x == 41
                        && bar->RefThumb().s9.borderFrame.uvRect.x == 41
                        && bar->RefTrack().s9.borderColor == xx::RGBA8{ 80, 120, 160, 100 };
                }
                moveOnBar(*horizontal, horizontal->size * 0.5f);
                borderApplied = borderApplied && horizontal->RefThumb().s9.borderColor == xx::RGBA8_Green
                    && vertical->RefThumb().s9.borderColor == xx::RGBA8{ 80, 120, 160, 100 };
                scrollbarSkin->scrollView = originalStates;
                leaveBars();
                view->FillTransRecursive();
                check(borderApplied && view->RefBackground().s9.borderFrame.uvRect.data == 0
                    && horizontal->RefTrack().s9.borderFrame.uvRect.data == 0
                    && horizontal->RefThumb().s9.borderFrame.uvRect.data == 0
                    && vertical->RefTrack().s9.borderFrame.uvRect.data == 0
                    && vertical->RefThumb().s9.borderFrame.uvRect.data == 0,
                    "scroll view background tracks and thumbs apply skin borders and hover colors and clear removed borders");
            }
            {
                auto originalViewConfig = scrollbarSkin->scrollView.normal;
                auto originalBackground = scrollbarSkin->scrollView.normal.background.color;
                leaveBars();
                auto& background = view->RefBackground();
                auto originalTrack = horizontal->RefTrack().s9.color;
                testScrollbar.scrollBarTrack.color = xx::RGBA8_Red;
                testScrollbar.scrollBarHeight = 14.f;
                scrollbarSkin->scrollView.normal.background.color = xx::RGBA8_Green;
                view->Draw();
                tick();
                check(!view->scrollBarsDirty && almostEqual(horizontal->size.y, 12.f)
                    && horizontal->RefTrack().s9.color == originalTrack
                    && background.s9.color == originalBackground,
                    "Draw and Update preserve scrollbar layout and appearance until explicitly refreshed");
                view->UpdateContentPosition(view->children[0]->position);
                view->InitContentSize(view->children[0]->size);
                check(!view->scrollBarsDirty && almostEqual(horizontal->size.y, 12.f)
                    && horizontal->RefTrack().s9.color == originalTrack,
                    "unchanged content position and size skip scrollbar refreshes");

                view->FillTrans();
                view->Draw();
                auto explicitRefreshApplied = !view->scrollBarsDirty
                    && almostEqual(horizontal->size.y, 14.f)
                    && horizontal->RefTrack().s9.color == xx::RGBA8_Red
                    && background.s9.color == xx::RGBA8_Green;
                scrollbarSkin->scrollView.normal.background.color = xx::RGBA8_Blue;
                view->scrollBarsDirty = true;
                view->Draw();
                check(view->scrollBarsDirty && background.s9.color == xx::RGBA8_Green,
                    "Draw leaves pending scrollbar layout and background state unchanged");
                game.UpdateUILayout();
                check(explicitRefreshApplied && !view->scrollBarsDirty
                    && almostEqual(horizontal->size.y, 14.f)
                    && horizontal->RefTrack().s9.color == xx::RGBA8_Red
                    && background.s9.color == xx::RGBA8_Green,
                    "FillTrans refreshes background and bars while scrollbar layout alone preserves the background");

                scrollbarSkin->scrollView.normal.background.color = xx::RGBA8_Yellow;
                view->SetHorizontalScrollBarAlpha(0.75f);
                auto backgroundUnchanged = !view->scrollBarsDirty && background.s9.color == xx::RGBA8_Green;
                auto oldPosition = view->children[0]->position;
                auto moved = view->UpdateContentPosition({ oldPosition.x == 0.f ? -1.f : 0.f, oldPosition.y });
                backgroundUnchanged = backgroundUnchanged && moved
                    && !view->scrollBarsDirty && background.s9.color == xx::RGBA8_Green;
                view->UpdateContentPosition(oldPosition);
                view->SetHorizontalScrollBarAlpha(1.f);
                view->FillTrans();
                view->Draw();
                check(backgroundUnchanged && !view->scrollBarsDirty
                    && background.s9.color == xx::RGBA8_Yellow,
                    "scrollbar setters and content movement preserve background caches until FillTrans");
                scrollbarRoot->Resize(scrollbarRoot->scale);
                game.UpdateUILayout();
                view->Draw();
                check(brightnessIs(*horizontal, 0.35f) && brightnessIs(*vertical, 0.35f),
                    "layout after a parent transform restores idle scrollbar brightness before drawing");

                game.mousePos = horizontal->trans()(horizontal->size * 0.5f);
                game.UpdateUILayout();
                view->Draw();
                auto hoverUpdated = horizontal->focused && !vertical->focused
                    && brightnessIs(*horizontal, 1.f) && brightnessIs(*vertical, 0.35f);
                game.mousePos = view->trans()({ -20, -20 });
                game.UpdateUILayout();
                view->Draw();
                check(hoverUpdated && !view->scrollBarsDirty && !horizontal->focused
                    && brightnessIs(*horizontal, 0.35f),
                    "layout updates scrollbar hover transitions without rebuilding the view or requiring Draw");
                scrollbarSkin->scrollView.normal = originalViewConfig;
                view->FillTrans();
                tick();
            }
            {
                auto originalViewStates = scrollbarSkin->scrollView;
                auto sliderTrackColor = scrollbarSkin->slider.bar.color;
                auto sliderThumbColor = scrollbarSkin->slider.block.color;
                auto& defaults = scrollbarSkin->scrollView.normal;
                auto& highlightDefaults = scrollbarSkin->scrollView.highlight;
                auto& darkDefaults = scrollbarSkin->scrollView.dark;
                auto copyDarkLayout = [&] {
                    darkDefaults.scrollBarWidth = defaults.scrollBarWidth;
                    darkDefaults.scrollBarHeight = defaults.scrollBarHeight;
                    darkDefaults.scrollBarHorizontalAlpha = defaults.scrollBarHorizontalAlpha;
                    darkDefaults.scrollBarVerticalAlpha = defaults.scrollBarVerticalAlpha;
                };
                auto inheritSkinDefaults = [&] {
                    view->scrollBarWidth = view->scrollBarHeight = -1.f;
                    view->scrollBarAlpha[0] = view->scrollBarAlpha[1] = -1.f;
                    view->scrollBarsDirty = true;
                    tick();
                };
                inheritSkinDefaults();
                defaults.scrollBarWidth = 22.f;
                defaults.scrollBarHeight = 16.f;
                defaults.scrollBarHorizontalAlpha = 0.55f;
                defaults.scrollBarVerticalAlpha = 0.65f;
                defaults.scrollBarTrack.color = { 40, 80, 120, 192 };
                defaults.scrollBarThumb.color = { 160, 200, 240, 160 };
                defaults.scrollBarColorplus = 0.2f;
                highlightDefaults.scrollBarColorplus = 0.8f;
                darkDefaults.scrollBarColorplus = 0.08f;
                view->scrollBarsDirty = true;
                leaveBars();
                check(almostEqual(horizontal->size.y, 16.f) && almostEqual(vertical->size.x, 22.f)
                    && alphaIs(*horizontal, 0.55f) && alphaIs(*vertical, 0.65f),
                    "existing scrollbars dynamically inherit skin dimensions and per-axis opacity");
                check(horizontal->RefTrack().s9.color == defaults.scrollBarTrack.color
                    && vertical->RefThumb().s9.color == defaults.scrollBarThumb.color
                    && horizontal->RefTrack().s9.color.r == 40
                    && horizontal->RefTrack().s9.color.g == 80
                    && vertical->RefThumb().s9.color.b == 240,
                    "scrollbars render independent skin track and thumb colors including alpha");
                check(brightnessIs(*horizontal, 0.2f) && brightnessIs(*vertical, 0.2f),
                    "idle scrollbar brightness comes from the skin");
                moveOnBar(*horizontal, horizontal->size * 0.5f);
                check(horizontal->focused && brightnessIs(*horizontal, 0.8f)
                    && brightnessIs(*vertical, 0.2f),
                    "hovered scrollbar brightness comes from the skin without affecting the other axis");
                copyDarkLayout();
                view->SetEnabledRecursive(false);
                view->FillTransRecursive();
                tick();
                check(!horizontal->focused && !vertical->focused
                    && brightnessIs(*horizontal, 0.08f) && brightnessIs(*vertical, 0.08f),
                    "disabled scrollbar brightness comes directly from the dark skin state");
                view->SetEnabledRecursive(true);
                view->FillTransRecursive();
                leaveBars();
                auto normalConfig = defaults;
                auto highlightedConfig = highlightDefaults;
                auto darkConfig = darkDefaults;
                defaults.scrollBarColorplus = 0.75f;
                highlightDefaults.scrollBarColorplus = 1.5f;
                darkDefaults.scrollBarColorplus = 0.6f;
                darkDefaults.scrollBarTrack.color = xx::RGBA8_Blue;
                darkDefaults.scrollBarThumb.color = xx::RGBA8_Red;
                view->scrollBarsDirty = true;
                leaveBars();
                auto stateBrightness = brightnessIs(*horizontal, 0.75f);
                moveOnBar(*horizontal, horizontal->size * 0.5f);
                stateBrightness = stateBrightness && brightnessIs(*horizontal, 1.5f);
                copyDarkLayout();
                view->SetEnabledRecursive(false);
                view->FillTransRecursive();
                tick();
                stateBrightness = stateBrightness && brightnessIs(*horizontal, 0.6f)
                    && horizontal->RefTrack().s9.color == xx::RGBA8_Blue
                    && horizontal->RefThumb().s9.color == xx::RGBA8_Red;
                view->SetEnabledRecursive(true);
                view->FillTransRecursive();
                tick();
                check(stateBrightness && brightnessIs(*horizontal, 1.5f),
                    "scrollbar normal highlight and dark colorplus independently control state brightness");


                defaults.scrollBarWidth = 22.f;
                defaults.scrollBarHeight = 16.f;
                defaults.scrollBarHorizontalAlpha = 0.55f;
                defaults.scrollBarVerticalAlpha = 0.65f;
                highlightDefaults.scrollBarWidth = 28.f;
                highlightDefaults.scrollBarHeight = 20.f;
                highlightDefaults.scrollBarHorizontalAlpha = 0.85f;
                highlightDefaults.scrollBarVerticalAlpha = 0.95f;
                highlightDefaults.background.color = xx::RGBA8_Green;
                darkDefaults.scrollBarWidth = 18.f;
                darkDefaults.scrollBarHeight = 12.f;
                darkDefaults.scrollBarHorizontalAlpha = 0.3f;
                darkDefaults.scrollBarVerticalAlpha = 0.4f;
                darkDefaults.background.color = xx::RGBA8_Blue;
                view->scrollBarWidth = view->scrollBarHeight = -1.f;
                view->scrollBarAlpha[0] = view->scrollBarAlpha[1] = -1.f;
                leaveBars();
                view->SetEnabledRecursive(false);
                tick();
                auto disabledAppearanceApplied = almostEqual(horizontal->size.y, 12.f)
                    && almostEqual(vertical->size.x, 18.f) && alphaIs(*horizontal, 0.3f)
                    && alphaIs(*vertical, 0.4f) && view->RefBackground().s9.color == xx::RGBA8_Blue;
                view->SetEnabledRecursive(true);
                tick();
                auto normalAppearanceRestored = almostEqual(horizontal->size.y, 16.f)
                    && almostEqual(vertical->size.x, 22.f) && alphaIs(*horizontal, 0.55f)
                    && alphaIs(*vertical, 0.65f);
                game.HandleMouseMove(view->trans()(view->size * 0.5f));
                tick();
                auto highlightAppearanceApplied = almostEqual(horizontal->size.y, 20.f)
                    && almostEqual(vertical->size.x, 28.f) && alphaIs(*horizontal, 0.85f)
                    && alphaIs(*vertical, 0.95f) && view->RefBackground().s9.color == xx::RGBA8_Green;
                leaveBars();
                check(disabledAppearanceApplied && normalAppearanceRestored && highlightAppearanceApplied
                    && almostEqual(horizontal->size.y, 16.f) && almostEqual(vertical->size.x, 22.f),
                    "ScrollView refreshes background and scrollbar state appearance during hover and disable transitions");

                defaults = normalConfig;
                highlightDefaults = highlightedConfig;
                darkDefaults = darkConfig;
                view->scrollBarsDirty = true;
                leaveBars();

                view->SetVerticalScrollBarEnabled(true, 30.f).SetHorizontalScrollBarAlpha(0.25f);
                defaults.scrollBarWidth = 24.f;
                defaults.scrollBarHeight = 18.f;
                defaults.scrollBarHorizontalAlpha = 0.45f;
                defaults.scrollBarVerticalAlpha = 0.75f;
                defaults.scrollBarThumb.color = xx::RGBA8_Yellow;
                view->scrollBarsDirty = true;
                tick();
                check(almostEqual(vertical->size.x, 30.f) && almostEqual(horizontal->size.y, 18.f)
                    && alphaIs(*horizontal, 0.25f) && alphaIs(*vertical, 0.75f)
                    && vertical->RefThumb().s9.color == xx::RGBA8_Yellow,
                    "overriding one axis dimension and opacity leaves other skin parameters inherited");

                auto replacementScrollbarSkin = xx::MakeShared<xx::Skin>();
                replacementScrollbarSkin->scrollView = originalViewStates;
                replacementScrollbarSkin->scrollView.normal.scrollBarWidth = 27.f;
                replacementScrollbarSkin->scrollView.normal.scrollBarHeight = 19.f;
                replacementScrollbarSkin->scrollView.normal.scrollBarHorizontalAlpha = 0.8f;
                replacementScrollbarSkin->scrollView.normal.scrollBarVerticalAlpha = 0.3f;
                replacementScrollbarSkin->scrollView.normal.scrollBarTrack.color = xx::RGBA8_Green;
                game.defaultSkin = replacementScrollbarSkin;
                view->scrollBarsDirty = true;
                tick();
                check(view->skin == scrollbarSkin
                    && almostEqual(vertical->size.x, 30.f) && almostEqual(horizontal->size.y, 18.f)
                    && alphaIs(*horizontal, 0.25f) && alphaIs(*vertical, 0.75f)
                    && horizontal->RefTrack().s9.color == defaults.scrollBarTrack.color,
                    "replacing defaultSkin preserves the view's captured scrollbar skin and overrides");
                view->SetSkin(replacementScrollbarSkin);
                tick();
                check(almostEqual(vertical->size.x, 30.f) && almostEqual(horizontal->size.y, 19.f)
                    && alphaIs(*horizontal, 0.25f) && alphaIs(*vertical, 0.3f)
                    && horizontal->RefTrack().s9.color == xx::RGBA8_Green
                    && view->skin == replacementScrollbarSkin,
                    "assigning the view skin updates scrollbar properties and retains explicit overrides");
                inheritSkinDefaults();
                check(almostEqual(vertical->size.x, 27.f) && almostEqual(horizontal->size.y, 19.f)
                    && alphaIs(*horizontal, 0.8f) && alphaIs(*vertical, 0.3f),
                    "unset per-axis dimensions and opacity inherit from the assigned view skin");
                game.defaultSkin = scrollbarSkin;
                view->SetSkin(scrollbarSkin);
                tick();

                auto customSkin = xx::MakeShared<xx::Skin>();
                customSkin->scrollView = originalViewStates;
                auto& customScrollbar = customSkin->scrollView.normal;
                customScrollbar.scrollBarWidth = 26.f;
                customScrollbar.scrollBarHeight = 20.f;
                customScrollbar.scrollBarHorizontalAlpha = 0.6f;
                customScrollbar.scrollBarVerticalAlpha = 0.4f;
                customScrollbar.scrollBarTrack.color = xx::RGBA8_Red;
                customScrollbar.scrollBarThumb.color = xx::RGBA8_Blue;
                customScrollbar.scrollBarTrack.textureScale = { 2.f, 4.f };
                view->SetSkin(customSkin);
                tick();
                check(view->skin == customSkin
                    && almostEqual(vertical->size.x, 26.f) && almostEqual(horizontal->size.y, 20.f)
                    && alphaIs(*horizontal, 0.6f) && alphaIs(*vertical, 0.4f)
                    && horizontal->RefTrack().s9.color == xx::RGBA8_Red
                    && vertical->RefThumb().s9.color == xx::RGBA8_Blue
                    && horizontal->RefTrack().s9.texScale == xx::XY{ 2.f, 4.f },
                    "an assigned view skin supplies independent scrollbar dimensions opacity colors and nine-slice settings");
                defaults.scrollBarWidth = 31.f;
                defaults.scrollBarTrack.color = xx::RGBA8_Green;
                view->scrollBarsDirty = true;
                tick();
                check(almostEqual(vertical->size.x, 26.f)
                    && horizontal->RefTrack().s9.color == xx::RGBA8_Red,
                    "the assigned view skin is unaffected by changes to the default skin");
                view->SetVerticalScrollBarEnabled(true, 34.f).SetHorizontalScrollBarAlpha(0.2f);
                check(almostEqual(vertical->size.x, 34.f) && almostEqual(horizontal->size.y, 20.f)
                    && alphaIs(*horizontal, 0.2f) && alphaIs(*vertical, 0.4f),
                    "existing per-axis setters take priority over the view skin");
                view->SetSkin(scrollbarSkin);
                tick();
                check(view->skin == scrollbarSkin
                    && almostEqual(vertical->size.x, 34.f) && almostEqual(horizontal->size.y, 18.f)
                    && alphaIs(*horizontal, 0.2f) && alphaIs(*vertical, 0.75f),
                    "restoring the original view skin preserves explicit per-axis overrides");
                check(defaults.scrollBarTrack.color == xx::RGBA8_Green && defaults.scrollBarThumb.color == xx::RGBA8_Yellow
                    && scrollbarSkin->slider.bar.color == sliderTrackColor
                    && scrollbarSkin->slider.block.color == sliderThumbColor,
                    "per-view scrollbar styling does not mutate the shared skin or Slider appearance");

                inheritSkinDefaults();
                view->SetHorizontalScrollBarEnabled(true, 0.f).SetVerticalScrollBarAlpha(0.f);
                check(!shown(0) && shown(1) && alphaIs(*vertical, 0.f)
                    && horizontal->size.IsZeroSimple() && !registered(0),
                    "explicit zero thickness and opacity override nonzero skin defaults");
                defaults.scrollBarWidth = -5.f;
                defaults.scrollBarHeight = -3.f;
                defaults.scrollBarHorizontalAlpha = -0.5f;
                defaults.scrollBarVerticalAlpha = 2.f;
                inheritSkinDefaults();
                check(!shown(0) && !shown(1) && !registered(0) && !registered(1)
                    && horizontal->size.IsZeroSimple() && vertical->size.IsZeroSimple()
                    && alphaIs(*horizontal, 0.f) && alphaIs(*vertical, 1.f),
                    "invalid skin dimensions and opacity are clamped before use");
                defaults.scrollBarWidth = 2000.f;
                defaults.scrollBarHeight = 0.f;
                view->scrollBarsDirty = true;
                tick();
                bool skinWidthClamped = shown(1) && almostEqual(vertical->size.x, view->size.x)
                    && alphaIs(*vertical, 1.f);
                defaults.scrollBarWidth = 0.f;
                defaults.scrollBarHeight = 2000.f;
                view->scrollBarsDirty = true;
                tick();
                check(skinWidthClamped && shown(0) && almostEqual(horizontal->size.y, view->size.y)
                    && alphaIs(*horizontal, 0.f),
                    "skin scrollbar dimensions remain limited by their viewport axes");
                scrollbarSkin->scrollView = originalViewStates;
                inheritSkinDefaults();

                defaults.scrollBarTrack.frame.uvRect.x = 3;
                defaults.scrollBarThumb.frame.uvRect.x = 5;
                highlightDefaults.scrollBarTrack = defaults.scrollBarTrack;
                highlightDefaults.scrollBarThumb = defaults.scrollBarThumb;
                highlightDefaults.scrollBarTrack.frame.uvRect.x = 17;
                highlightDefaults.scrollBarThumb.frame.uvRect.x = 19;
                highlightDefaults.scrollBarTrack.textureScale = { 2, 4 };
                highlightDefaults.scrollBarThumb.color = xx::RGBA8_Red;
                view->scrollBarsDirty = true;
                leaveBars();
                moveOnBar(*horizontal, horizontal->size * 0.5f);
                check(horizontal->focused && !vertical->focused
                    && horizontal->RefTrack().s9.frame.uvRect.x == 17
                    && horizontal->RefThumb().s9.frame.uvRect.x == 19
                    && horizontal->RefTrack().s9.texScale == xx::XY{ 2, 4 }
                    && horizontal->RefThumb().s9.color == xx::RGBA8_Red
                    && vertical->RefTrack().s9.frame.uvRect.x == 3,
                    "scrollbar hover switches complete track and thumb appearance independently for each axis");
                pressThumb(*horizontal);
                moveOnBar(*horizontal, { horizontal->size.x + 100, -100 });
                check(owns(horizontal) && horizontal->dragging && horizontal->focused
                    && horizontal->RefTrack().s9.frame.uvRect.x == 17
                    && horizontal->RefThumb().s9.color == xx::RGBA8_Red,
                    "scrollbar capture keeps highlighted track and thumb after dragging outside");
                releaseDrag();
                check(!horizontal->focused
                    && horizontal->RefTrack().s9.frame.uvRect.x == 3
                    && horizontal->RefThumb().s9.frame.uvRect.x == 5
                    && horizontal->RefTrack().s9.texScale == defaults.scrollBarTrack.textureScale
                    && horizontal->RefThumb().s9.color == defaults.scrollBarThumb.color,
                    "releasing scrollbar capture outside restores its complete normal appearance");
                scrollbarSkin->scrollView = originalViewStates;
                inheritSkinDefaults();
            }
            leaveBars();
            check(!horizontal->focused && !vertical->focused
                && brightnessIs(*horizontal, 0.35f) && brightnessIs(*vertical, 0.35f),
                "idle scrollbar tracks and thumbs are dim");
            moveOnBar(*horizontal, horizontal->size * 0.5f);
            check(horizontal->focused && !vertical->focused
                && brightnessIs(*horizontal, 1.f) && brightnessIs(*vertical, 0.35f),
                "hovering the horizontal track highlights only that scrollbar");
            moveOnBar(*vertical, vertical->size * 0.5f);
            check(!horizontal->focused && vertical->focused
                && brightnessIs(*horizontal, 0.35f) && brightnessIs(*vertical, 1.f),
                "hovering the vertical track highlights only that scrollbar");
            leaveBars();
            check(!horizontal->focused && !vertical->focused
                && brightnessIs(*horizontal, 0.35f) && brightnessIs(*vertical, 0.35f),
                "leaving the tracks restores both scrollbar brightnesses");
            auto originalContentPosition = view->children[0]->position;
            for (int axis = 0; axis < 2; ++axis) {
                auto bar = view->scrollBars[axis].TryGetPointer();
                pressThumb(*bar);
                moveOnBar(*bar, { bar->size.x + 100, -100 });
                check(owns(bar) && bar->focused && brightnessIs(*bar, 1.f),
                    std::format("axis {} scrollbar stays highlighted while dragging outside", axis));
                releaseDrag();
                check(!bar->focused && brightnessIs(*bar, 0.35f),
                    std::format("axis {} scrollbar dims after release outside", axis));
            }
            moveOnBar(*horizontal, horizontal->size * 0.5f);
            view->SetEnabledRecursive(false);
            view->FillTransRecursive();
            tick();
            bool disabledIsDim = !horizontal->focused && !vertical->focused
                && horizontal->RefThumb().s9.colorplus < 1.f;
            view->SetEnabledRecursive(true);
            view->FillTransRecursive();
            view->SetVisibleRecursive(false);
            view->FillTransRecursive();
            tick();
            check(disabledIsDim && !horizontal->focused && !vertical->focused
                && !horizontal->visible && !vertical->visible && !registered(0) && !registered(1),
                "disabled and hidden views do not leave scrollbars highlighted");
            view->SetVisibleRecursive(true);
            view->FillTransRecursive();
            leaveBars();
            check(registered(0) && registered(1), "showing the view restores both scrollbar grid registrations");

            auto wheelSpeedEqual = [](float a, float b) { return std::abs(a - b) < 0.001f; };
            auto originalWheelSpeed = (view->mouseWheelY / xx::ScrollView::cMouseWheelBaseSpeed);
            check(wheelSpeedEqual(originalWheelSpeed, 1.f) && wheelSpeedEqual(view->mouseWheelY, xx::ScrollView::cMouseWheelBaseSpeed),
                "default 1x wheel speed uses the configured baseline");
            check(&view->SetMouseWheelSpeed(0.5f) == view.pointer
                && wheelSpeedEqual((view->mouseWheelY / xx::ScrollView::cMouseWheelBaseSpeed), 0.5f)
                && wheelSpeedEqual(view->mouseWheelY, xx::ScrollView::cMouseWheelBaseSpeed * 0.5f),
                "wheel speed setter is chainable and accepts a fractional multiplier");
            auto wheelOnce = [&](int button) {
                game.HandleMouseMove(view->trans()(view->size * 0.5f));
                game.mouse[button].Press();
                tick();
                game.mouse[button].Release();
            };
            xx::XY middlePosition{ view->dragLimit.x * 0.5f, view->dragLimit.y * 0.5f };
            view->SetMouseWheelSpeed(1.f);
            view->UpdateContentPosition(middlePosition);
            wheelOnce(GLFW_MOUSE_BUTTON_WHEEL_DOWN);
            auto baselineDistance = view->children[0]->position.y - middlePosition.y;
            check(wheelSpeedEqual(baselineDistance, xx::ScrollView::cMouseWheelBaseSpeed),
                "1x wheel input moves by the new base speed");
            view->SetMouseWheelSpeed(0.5f);
            view->UpdateContentPosition(middlePosition);
            wheelOnce(GLFW_MOUSE_BUTTON_WHEEL_DOWN);
            auto slowDistance = view->children[0]->position.y - middlePosition.y;
            view->SetMouseWheelSpeed(2.f);
            view->UpdateContentPosition(middlePosition);
            wheelOnce(GLFW_MOUSE_BUTTON_WHEEL_DOWN);
            check(wheelSpeedEqual(slowDistance, baselineDistance * 0.5f)
                && wheelSpeedEqual(view->children[0]->position.y - middlePosition.y, baselineDistance * 2.f)
                && almostEqual(view->children[0]->position.x, middlePosition.x)
                && almostEqual(vertical->thumbOffset, (view->children[0]->position.y / view->dragLimit.y)
                    * (vertical->size.y - vertical->thumbLength)),
                "0.5x and 2x wheel multipliers scale distance and synchronize the thumb");
            view->SetMouseWheelSpeed(0);
            auto stoppedPosition = view->children[0]->position;
            wheelOnce(GLFW_MOUSE_BUTTON_WHEEL_DOWN);
            wheelOnce(GLFW_MOUSE_BUTTON_WHEEL_UP);
            check(view->children[0]->position == stoppedPosition,
                "zero wheel speed stops scrolling in both directions");
            view->SetMouseWheelSpeed(-10);
            check(wheelSpeedEqual((view->mouseWheelY / xx::ScrollView::cMouseWheelBaseSpeed), 0) && wheelSpeedEqual(view->mouseWheelY, 0),
                "negative wheel multiplier is clamped to zero");
            view->SetMouseWheelSpeed(10000);
            wheelOnce(GLFW_MOUSE_BUTTON_WHEEL_DOWN);
            bool bottomClamped = almostEqual(view->children[0]->position.y, view->basePos.y)
                && almostEqual(vertical->thumbOffset, 0);
            wheelOnce(GLFW_MOUSE_BUTTON_WHEEL_UP);
            check(bottomClamped
                && almostEqual(view->children[0]->position.y, view->basePos.y + view->dragLimit.y)
                && almostEqual(vertical->thumbOffset, vertical->size.y - vertical->thumbLength),
                "large wheel speeds clamp at both content edges and keep the thumb synchronized");
            view->SetMouseWheelSpeed(originalWheelSpeed);
            view->UpdateContentPosition(originalContentPosition);
            leaveBars();
            view->SetHorizontalScrollBarEnabled(false);
            check(!shown(0) && shown(1) && !registered(0) && registered(1),
                "disabling horizontal removes its grid registration and leaves vertical enabled");
            view->SetHorizontalScrollBarEnabled();
            view->SetVerticalScrollBarEnabled(false);
            check(shown(0) && !shown(1) && registered(0) && !registered(1),
                "disabling vertical removes its grid registration and leaves horizontal enabled");
            view->SetVerticalScrollBarEnabled();
            horizontal = view->scrollBars[0].Lock();
            vertical = view->scrollBars[1].Lock();

            view->SetHorizontalScrollBarEnabled(true, 18);
            check(almostEqual(horizontal->size.y, 18) && almostEqual(vertical->size.x, 12)
                && registered(0) && registered(1),
                "horizontal scrollbar height can change without changing vertical width");
            view->SetVerticalScrollBarEnabled(true, 30);
            check(almostEqual(vertical->size.x, 30) && almostEqual(horizontal->size.y, 18)
                && almostEqual(horizontal->size.x, view->size.x - 30)
                && almostEqual(vertical->position.x, view->size.x - 30)
                && almostEqual(vertical->position.y, 18) && almostEqual(vertical->size.y, view->size.y - 18)
                && almostEqual(horizontal->children[1]->size.y, 18) && almostEqual(vertical->children[1]->size.x, 30),
                "different scrollbar thicknesses update tracks, thumbs, and their shared corner");
            view->SetHorizontalScrollBarEnabled(false).SetVerticalScrollBarEnabled(false);
            view->SetHorizontalScrollBarEnabled().SetVerticalScrollBarEnabled();
            check(almostEqual(horizontal->size.y, 18) && almostEqual(vertical->size.x, 30),
                "existing scrollbar toggle calls preserve previously configured thicknesses");
            view->SetHorizontalScrollBarEnabled(false, 20).SetVerticalScrollBarEnabled(false, 24);
            view->SetHorizontalScrollBarEnabled().SetVerticalScrollBarEnabled();
            check(almostEqual(horizontal->size.y, 20) && almostEqual(vertical->size.x, 24),
                "thickness configured while disabled is used when a scrollbar is reenabled");
            view->SetHorizontalScrollBarEnabled(true, 0);
            check(!shown(0) && shown(1) && almostEqual(vertical->position.y, 0)
                && almostEqual(vertical->size.y, view->size.y) && !registered(0) && registered(1),
                "zero horizontal height hides that bar and gives vertical the full track");
            view->SetHorizontalScrollBarEnabled(true, 18).SetVerticalScrollBarEnabled(true, 0);
            check(shown(0) && !shown(1) && almostEqual(horizontal->size.x, view->size.x)
                && registered(0) && !registered(1),
                "zero vertical width hides that bar and gives horizontal the full track");
            view->SetHorizontalScrollBarEnabled(true, 2000);
            bool heightClamped = shown(0) && almostEqual(horizontal->size.y, view->size.y);
            view->SetHorizontalScrollBarEnabled(true, 0).SetVerticalScrollBarEnabled(true, 2000);
            check(heightClamped && shown(1) && almostEqual(vertical->size.x, view->size.x),
                "each scrollbar thickness is limited by its own viewport dimension");
            view->SetHorizontalScrollBarEnabled(true, 18).SetVerticalScrollBarEnabled(true, 30);
            view->UpdateContentPosition({ -180, view->dragLimit.y * 0.5f });
            pressThumb(*horizontal);
            moveOnBar(*horizontal, { horizontal->size.x + 100, -60 });
            check(owns(horizontal) && horizontal->dragging && almostEqual(view->children[0]->position.x, view->dragLimit.x),
                "custom-height horizontal scrollbar retains scaled dragging outside its bounds");
            releaseDrag();
            pressThumb(*vertical);
            moveOnBar(*vertical, { vertical->size.x + 100, vertical->size.y + 100 });
            check(owns(vertical) && vertical->dragging
                && almostEqual(view->children[0]->position.y, view->basePos.y + view->dragLimit.y),
                "custom-width vertical scrollbar retains scaled dragging outside its bounds");
            releaseDrag();
            view->SetHorizontalScrollBarEnabled(true, 12).SetVerticalScrollBarEnabled(true, 12);

            view->InitContentSize({ 100, 80 });
            check(!shown(0) && !shown(1) && !registered(0) && !registered(1),
                "enabled scrollbars hide and leave the grid when content fits the viewport");
            view->InitContentSize({ 540, 80 });
            bool horizontalOnly = shown(0) && !shown(1);
            view->InitContentSize({ 100, 420 });
            check(horizontalOnly && !shown(0) && shown(1),
                "each scrollbar appears only when its own axis overflows");
            view->InitContentSize({ 0, 0 });
            check(!shown(0) && !shown(1) && !registered(0) && !registered(1),
                "zero-sized content hides both bars without grid registrations or invalid geometry");
            auto zeroViewport = scrollbarRoot->Make<xx::ScrollView>();
            zeroViewport->Init(20, { 800, 0 }, 0, 1, {}, { 540, 420 });
            zeroViewport->SetHorizontalScrollBarEnabled().SetVerticalScrollBarEnabled();
            check(!zeroViewport->scrollBars[0]->visible && !zeroViewport->scrollBars[1]->visible
                && zeroViewport->indexAtUiGrid == -1 && zeroViewport->scrollBars[0]->indexAtUiGrid == -1
                && zeroViewport->scrollBars[1]->indexAtUiGrid == -1,
                "zero-sized viewport keeps overflowing scrollbars hidden");
            view->InitContentSize({ 540, 420 });
            check(shown(0) && shown(1) && registered(0) && registered(1),
                "enabled scrollbars reappear and register again when content grows");
            view->UpdateContentPosition({ -180, view->dragLimit.y });
            pressThumb(*horizontal);
            check(owns(horizontal) && horizontal->dragging,
                "horizontal thumb captures a left-button drag");
            moveOnBar(*horizontal, { -100, -60 });
            check(owns(horizontal) && horizontal->dragging && almostEqual(view->children[0]->position.x, 0)
                && almostEqual(view->children[0]->position.y, view->dragLimit.y),
                "horizontal drag continues outside the track and clamps at the left edge");
            moveOnBar(*horizontal, { horizontal->size.x + 100, horizontal->size.y + 60 });
            check(owns(horizontal) && almostEqual(view->children[0]->position.x, view->dragLimit.x),
                "horizontal drag outside the opposite edge clamps at the right edge");
            releaseDrag();
            check(!game.uiHandler && !horizontal->dragging,
                "releasing outside the scrollbar clears its drag capture");

            view->UpdateContentPosition({ 0, view->dragLimit.y });
            pressThumb(*vertical);
            moveOnBar(*vertical, { vertical->size.x + 80, -100 });
            check(owns(vertical) && vertical->dragging && almostEqual(view->children[0]->position.y, view->basePos.y)
                && almostEqual(view->children[0]->position.x, 0),
                "dragging the vertical thumb down reaches the bottom without moving horizontally");
            moveOnBar(*vertical, { -80, vertical->size.y + 100 });
            check(owns(vertical) && almostEqual(view->children[0]->position.y, view->basePos.y + view->dragLimit.y),
                "dragging the vertical thumb up reaches the top");
            releaseDrag();
            check(!game.uiHandler && !vertical->dragging,
                "vertical capture also releases outside the view");

            view->UpdateContentPosition({ 0, view->dragLimit.y });
            pressThumb(*horizontal);
            moveOnBar(*horizontal, { horizontal->size.x * 0.5f, -40 });
            check(almostEqual(view->children[0]->position.x, view->dragLimit.x * 0.5f),
                "thumb dragging uses local coordinates under parent and view scaling");
            releaseDrag();
            view->UpdateContentPosition({ 0, view->dragLimit.y * 0.5f });
            game.HandleMouseMove(horizontal->trans()({ horizontal->size.x - 1, horizontal->size.y * 0.5f }));
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            tick();
            check(owns(horizontal) && horizontal->dragging && almostEqual(view->children[0]->position.x, view->dragLimit.x),
                "clicking empty track moves the thumb toward the mouse and starts a drag");
            releaseDrag();
            auto beforeWheel = view->children[0]->position.y;
            game.HandleMouseMove(view->trans()(view->size * 0.5f));
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Press();
            tick();
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Release();
            check(almostEqual(view->children[0]->position.y, beforeWheel + view->mouseWheelY)
                && almostEqual(vertical->thumbOffset, (view->children[0]->position.y / view->dragLimit.y)
                    * (vertical->size.y - vertical->thumbLength)),
                "mouse wheel scrolling immediately synchronizes the vertical thumb");
            pressThumb(*vertical);
            view->enabled = false;
            view->FillTrans();
            tick();
            check(!game.uiHandler && !vertical->dragging && !horizontal->enabled && !vertical->enabled,
                "disabling the whole view releases an active scrollbar drag");
            view->enabled = true;
            view->FillTrans();
            releaseDrag();
            pressThumb(*horizontal);
            view->SetHorizontalScrollBarEnabled(false);
            check(!game.uiHandler && !horizontal->dragging && !shown(0) && shown(1),
                "disabling a dragged horizontal scrollbar releases capture and preserves vertical");
            releaseDrag();
            view->SetHorizontalScrollBarEnabled();
            horizontal = view->scrollBars[0].Lock();

            view->UpdateContentPosition({ -123, -100 });
            view->InitContentSize({ 720, 560 }, false);
            check(almostEqual(view->children[0]->position.x, -123) && almostEqual(view->children[0]->position.y, -100)
                && almostEqual(horizontal->thumbOffset, (-123 / view->dragLimit.x) * (horizontal->size.x - horizontal->thumbLength))
                && almostEqual(vertical->thumbOffset, (-100 / view->dragLimit.y) * (vertical->size.y - vertical->thumbLength)),
                "content resize without reset preserves offsets and synchronizes both thumbs");
            view->InitContentSize({ 900, 700 }, true);
            check(almostEqual(view->children[0]->position.x, 0)
                && almostEqual(view->children[0]->position.y, view->basePos.y + view->dragLimit.y)
                && almostEqual(horizontal->thumbOffset, 0)
                && almostEqual(vertical->thumbOffset, vertical->size.y - vertical->thumbLength),
                "content resize with reset synchronizes the top-left position and both thumbs");

            int coveredClicks{};
            auto covered = view->MakeContent<xx::Button>();
            covered->InitDerived<xx::Button>(1000000, -view->children[0]->position, 0, 1, view->size);
            covered->onClicked = [&] { ++coveredClicks; };
            pressThumb(*horizontal);
            check(owns(horizontal) && horizontal->dragging && !covered->pressedInScissor,
                "horizontal scrollbar receives presses above high-z content buttons");
            moveOnBar(*horizontal, { horizontal->size.x + 50, -30 });
            releaseDrag();
            covered->Update();
            check(coveredClicks == 0, "scrollbar dragging does not click the content underneath");
            covered->position = -view->children[0]->position;
            covered->FillTransRecursive();
            pressThumb(*vertical);
            check(owns(vertical) && vertical->dragging && !covered->pressedInScissor,
                "vertical scrollbar also receives presses above high-z content buttons");
            view->SetVerticalScrollBarEnabled(false);
            check(!game.uiHandler && !vertical->dragging && !shown(1) && shown(0),
                "disabling a dragged vertical scrollbar releases only its own capture");
            releaseDrag();
            covered->Update();
            check(coveredClicks == 0, "closing a scrollbar during dragging does not click underlying content");
            game.uiHandler.Reset();
            game.uiAutoUpdates.Clear();
            game.defaultSkin = std::move(previousSkin);
        }

        reset();
        game.uiAutoUpdates.Clear();
        {
            auto previousSkin = game.defaultSkin;
            auto previousDelta = game.delta;
            auto previousTime = game.time;
            auto inertiaSkin = xx::MakeShared<xx::Skin>();
            auto& inertiaScrollbar = inertiaSkin->scrollView.normal;
            inertiaScrollbar.scrollBarWidth = inertiaScrollbar.scrollBarHeight = 16.f;
            inertiaScrollbar.scrollBarHorizontalAlpha = inertiaScrollbar.scrollBarVerticalAlpha = 1.f;
            for (auto* appearance : { &inertiaScrollbar.scrollBarTrack, &inertiaScrollbar.scrollBarThumb }) {
                appearance->frame.uvRect = { 0, 0, 16, 16 };
                appearance->textureScale = { 3, 3 };
                appearance->center = { 2, 2, 2, 2 };
                appearance->color = xx::RGBA8_White;
            }
            inertiaScrollbar.scrollBarColorplus = 0.35f;
            inertiaSkin->scrollView.highlight = inertiaSkin->scrollView.dark = inertiaSkin->scrollView.normal;
            inertiaSkin->scrollView.highlight.scrollBarColorplus = 1.f;
            inertiaSkin->scrollView.dark.scrollBarColorplus = 0.175f;
            game.defaultSkin = inertiaSkin;
            auto inertiaRoot = xx::MakeShared<xx::Node>();
            inertiaRoot->InitRoot(1);
            auto view = inertiaRoot->Make<xx::ScrollView>();
            view->Init(2000, { -600, -400 }, 0, 1, { 200, 160 }, { 1200, 1000 });
            view->SetHorizontalScrollBarEnabled().SetVerticalScrollBarEnabled();
            auto closePosition = [](xx::XY a, xx::XY b) { return (a - b).Mag2() < 0.0001f; };
            float stepSeconds = 1.f / 60.f;
            auto tick = [&](int count = 1) {
                for (int i = 0; i < count; ++i) {
                    game.delta = stepSeconds;
                    game.time += stepSeconds;
                    view->Update();
                    for (auto& weak : view->scrollBars) {
                        if (auto bar = weak.TryGetPointer()) bar->Update();
                    }
                }
            };
            xx::XY cursorLocal{};
            auto pressContent = [&] {
                for (auto& button : game.mouse) button.Release();
                game.uiHandler.Reset();
                cursorLocal = { 90, 70 };
                game.mousePos = view->trans()(cursorLocal);
                view->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
                game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
            };
            auto beginDrag = [&](xx::XY position = xx::XY{ -500, -420 }) {
                view->UpdateContentPosition(position);
                pressContent();
            };
            auto moveContent = [&](xx::XY movement) {
                cursorLocal += movement;
                game.mousePos = view->trans()(cursorLocal);
                tick();
            };
            auto releaseContent = [&] {
                game.mouse[GLFW_MOUSE_BUTTON_LEFT].Release();
                tick();
            };
            auto flick = [&](xx::XY movement = xx::XY{ 4, 6 }, xx::XY position = xx::XY{ -500, -420 }) {
                beginDrag(position);
                for (int i = 0; i < 6; ++i) moveContent(movement);
                auto heldPosition = view->children[0]->position;
                releaseContent();
                return heldPosition;
            };
            auto releaseVelocity = [&] {
                auto before = view->children[0]->position;
                auto inverseIntegral = xx::ScrollView::cInertiaDecay
                    / (1.f - std::exp(-xx::ScrollView::cInertiaDecay * stepSeconds));
                releaseContent();
                return (view->children[0]->position - before) * inverseIntegral;
            };
            auto closeVelocity = [](xx::XY a, xx::XY b) { return (a - b).Mag2() < 0.01f; };

            stepSeconds = 0.05f;
            beginDrag();
            for (int i = 0; i < 8; ++i) moveContent({ 20, 0 });
            for (int i = 1; i <= 6; ++i) moveContent({ i * 2.f, float(i) });
            check(closeVelocity(releaseVelocity(), { 40.f / 0.3f, 20.f / 0.3f }),
                "release velocity averages only the last 0.3 seconds, including the release frame");
            stepSeconds = 0.02f;
            beginDrag();
            moveContent({ 3, 4 });
            moveContent({ 6, 8 });
            check(closeVelocity(releaseVelocity(), { 9.f / 0.06f, 12.f / 0.06f }),
                "a short drag divides displacement by its actual duration rather than the full window");

            stepSeconds = 0.1f;
            beginDrag();
            moveContent({ 10, 20 });
            stepSeconds = 0.07f;
            moveContent({ 14, 7 });
            stepSeconds = 0.09f;
            moveContent({ 21, -9 });
            stepSeconds = 0.08f;
            check(closeVelocity(releaseVelocity(), { 41.f / 0.3f, 10.f / 0.3f }),
                "the averaging window weights elapsed time and retains a fractional oldest sample");

            stepSeconds = 0.05f;
            beginDrag();
            for (int i = 0; i < 4; ++i) moveContent({ 10, 5 });
            auto movingReleaseVelocity = releaseVelocity();
            beginDrag();
            for (int i = 0; i < 4; ++i) moveContent({ 10, 5 });
            tick(2);
            auto pausedReleaseVelocity = releaseVelocity();
            check(closeVelocity(movingReleaseVelocity, { 160, 80 })
                && closeVelocity(pausedReleaseVelocity, { 100, 50 })
                && pausedReleaseVelocity.x < movingReleaseVelocity.x && pausedReleaseVelocity.y < movingReleaseVelocity.y,
                "a 0.1-second pause lowers the average velocity without clearing recent motion");
            beginDrag();
            for (int i = 0; i < 3; ++i) moveContent({ 10, -12 });
            for (int i = 0; i < 3; ++i) moveContent({ -4, 6 });
            check(closeVelocity(releaseVelocity(), { 8.f / 0.3f, -6.f / 0.3f }),
                "direction changes use signed displacement over the window instead of the final drag direction");
            beginDrag({ -5, -420 });
            moveContent({ 10, 0 });
            moveContent({ -4, 0 });
            check(closeVelocity(releaseVelocity(), { 1.f / 0.15f, 0 }),
                "the drag average records actual clamped content displacement rather than pointer movement");

            stepSeconds = 0.01f;
            beginDrag();
            moveContent({ 80, 0 });
            moveContent({ -40, 0 });
            auto averageBeforeLimit = releaseVelocity();
            // Two 200-unit samples average to 400 / 0.03 s ≈ 13333, above cMaxInertiaSpeed,
            // so the clamp here exercises the limit being applied after averaging.
            beginDrag();
            moveContent({ 200, 0 });
            moveContent({ 200, 0 });
            check(closeVelocity(averageBeforeLimit, { 40.f / 0.03f, 0 })
                && closeVelocity(releaseVelocity(), { xx::ScrollView::cMaxInertiaSpeed, 0 }),
                "the velocity limit applies after averaging, preserving fast samples that cancel each other");

            stepSeconds = 1.f / 60.f;
            beginDrag();
            for (int i = 0; i < 24; ++i) moveContent({ 4, 2 });
            stepSeconds = 0.01f;
            auto sixtyFpsReleaseVelocity = releaseVelocity();
            stepSeconds = 1.f / 30.f;
            beginDrag();
            for (int i = 0; i < 12; ++i) moveContent({ 8, 4 });
            stepSeconds = 0.01f;
            auto thirtyFpsReleaseVelocity = releaseVelocity();
            check(closeVelocity(sixtyFpsReleaseVelocity, { 232, 116 })
                && closeVelocity(thirtyFpsReleaseVelocity, sixtyFpsReleaseVelocity),
                "the same timed drag produces the same 0.3-second average at 30 and 60 updates per second");
            stepSeconds = 1.f / 60.f;

            auto heldPosition = flick();
            tick();
            auto coastingPosition = view->children[0]->position;
            check(!owns(view.pointer) && coastingPosition.x > heldPosition.x && coastingPosition.y > heldPosition.y,
                "releasing a content drag releases capture and coasts on both axes by default");
            auto firstPosition = view->children[0]->position;
            tick();
            auto firstStep = view->children[0]->position - firstPosition;
            tick(8);
            auto laterPosition = view->children[0]->position;
            tick();
            auto laterStep = view->children[0]->position - laterPosition;
            check(laterStep.x > 0 && laterStep.y > 0 && laterStep.x < firstStep.x && laterStep.y < firstStep.y,
                "content inertia gradually slows down instead of moving at a fixed speed");
            tick(180);
            auto stoppedPosition = view->children[0]->position;
            tick(20);
            check(closePosition(view->children[0]->position, stoppedPosition), "content inertia eventually stops");

            flick();
            pressContent();
            auto caughtPosition = view->children[0]->position;
            tick(3);
            releaseContent();
            tick(10);
            check(closePosition(view->children[0]->position, caughtPosition), "pressing content catches and stops an active glide");
            flick();
            auto staleHover = view->MakeContent<xx::Button>();
            staleHover->InitDerived<xx::Button>(2100, {}, 0, 1, { 20, 20 });
            staleHover->SetFocus();
            cursorLocal = { 90, 70 };
            game.mousePos = view->trans()(cursorLocal);
            view->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
            auto hoverCaughtPosition = view->children[0]->position;
            tick(3);
            check(owns(view.pointer) && !staleHover->focused && closePosition(view->children[0]->position, hoverCaughtPosition),
                "pressing a gliding view clears stale button hover and safely captures the drag");
            releaseContent();
            beginDrag();
            for (int i = 0; i < 6; ++i) moveContent({ 4, 6 });
            tick(24);
            auto restingPosition = view->children[0]->position;
            releaseContent();
            tick(20);
            check(closePosition(view->children[0]->position, restingPosition),
                "holding still beyond the 0.3-second averaging window does not launch stale inertia");

            flick({ 4, 6 }, { -4, -420 });
            auto edgePosition = view->children[0]->position;
            tick(3);
            check(view->children[0]->position.x == 0 && view->children[0]->position.y > edgePosition.y,
                "reaching a horizontal edge stops only horizontal inertia");
            flick({ -4, -6 }, { view->dragLimit.x + 4, view->dragLimit.y + 4 });
            tick(20);
            check(closePosition(view->children[0]->position, view->dragLimit), "negative inertia clamps at both content edges");
            view->InitContentSize({ 100, 1000 });
            auto singleAxisStart = flick({ 4, 6 }, { 0, -420 });
            tick(3);
            check(view->children[0]->position.x == 0 && view->children[0]->position.y > singleAxisStart.y,
                "an axis without overflow stays fixed while the other axis coasts");
            view->InitContentSize({ 1200, 1000 });

            check(&view->SetInertiaEnabled(false) == view.pointer, "inertia can be disabled with a chainable setter");
            auto disabledRelease = flick();
            tick(20);
            check(closePosition(view->children[0]->position, disabledRelease), "disabling inertia preserves dragging and stops at release");
            view->SetInertiaEnabled();
            flick();
            view->SetInertiaEnabled(false);
            auto disabledGlidePosition = view->children[0]->position;
            tick(20);
            check(closePosition(view->children[0]->position, disabledGlidePosition), "disabling inertia immediately stops an active glide");
            view->SetInertiaEnabled();
            flick();
            view->UpdateContentPosition({ -300, -300 });
            tick(20);
            check(closePosition(view->children[0]->position, { -300, -300 }), "programmatic content positioning cancels an active glide");
            flick();
            view->InitContentSize({ 1250, 1050 });
            auto resizedPosition = view->children[0]->position;
            tick(20);
            check(closePosition(view->children[0]->position, resizedPosition), "resetting content size cancels an active glide");
            view->InitContentSize({ 1200, 1000 });
            flick();
            view->SetVisibleRecursive(false);
            view->FillTransRecursive();
            tick();
            auto hiddenPosition = view->children[0]->position;
            view->SetVisibleRecursive(true);
            view->FillTransRecursive();
            tick(20);
            check(closePosition(view->children[0]->position, hiddenPosition), "hiding a view cancels inertia without resuming when shown");
            flick();
            view->SetEnabledRecursive(false);
            view->FillTransRecursive();
            tick();
            auto inactivePosition = view->children[0]->position;
            view->SetEnabledRecursive(true);
            view->FillTransRecursive();
            tick(20);
            check(closePosition(view->children[0]->position, inactivePosition), "disabling a view cancels inertia without resuming when enabled");

            flick();
            auto horizontal = view->scrollBars[0].TryGetPointer();
            game.mousePos = horizontal->trans()({ horizontal->thumbOffset + horizontal->thumbLength * 0.5f,
                horizontal->size.y * 0.5f });
            horizontal->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
            auto thumbPosition = view->children[0]->position;
            tick(3);
            releaseContent();
            tick(20);
            check(closePosition(view->children[0]->position, thumbPosition), "grabbing a scrollbar stops content inertia and its release does not coast");
            flick();
            view->SetMouseWheelSpeed(0);
            game.mousePos = view->trans()(view->size * 0.5f);
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Press();
            tick();
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Release();
            auto wheelPosition = view->children[0]->position;
            tick(20);
            check(closePosition(view->children[0]->position, wheelPosition), "wheel input cancels content inertia without creating new momentum");
            view->SetMouseWheelSpeed(1);

            flick();
            tick(30);
            auto sixtyFpsPosition = view->children[0]->position;
            flick();
            stepSeconds = 1.f / 30.f;
            tick(15);
            check((view->children[0]->position - sixtyFpsPosition).Mag2() < 0.25f,
                "the same glide travels a similar distance at 30 and 60 updates per second");
            stepSeconds = 1.f / 60.f;
            inertiaRoot->scale = { 1.5f, 0.75f };
            view->scale = { 2.f, 1.25f };
            inertiaRoot->FillTransRecursive();
            beginDrag();
            auto scaledStart = view->children[0]->position;
            moveContent({ 5, 7 });
            check(closePosition(view->children[0]->position, scaledStart + xx::XY{ 5, 7 }),
                "content dragging uses local coordinates under parent and view scaling");
            for (int i = 0; i < 5; ++i) moveContent({ 5, 7 });
            auto scaledRelease = view->children[0]->position;
            releaseContent();
            tick(3);
            check(view->children[0]->position.x > scaledRelease.x && view->children[0]->position.y > scaledRelease.y,
                "scaled content dragging retains inertia in both local axes");

            for (auto& button : game.mouse) button.Release();
            game.uiHandler.Reset();
            game.uiAutoUpdates.Clear();
            game.defaultSkin = std::move(previousSkin);
            game.delta = previousDelta;
            game.time = previousTime;
        }

        reset();
        game.uiAutoUpdates.Clear();
        {
            auto makeFont = [](int16_t fontSize = 32) {
                auto font = xx::MakeShared<xx::BMFont>();
                font->charArray.fill({});
                font->fontSize = font->lineHeight = fontSize;
                font->charArray['A'].width = 8;
                font->charArray['A'].height = 16;
                font->charArray['A'].xadvance = 10;
                return font;
            };
            auto makeAppearance = [](float textureScale, xx::RGBA8 color) {
                xx::S9Cfg appearance;
                appearance.frame.uvRect = { 0, 0, 16, 16 };
                appearance.textureScale = textureScale;
                appearance.center = { 2, 2, 2, 2 };
                appearance.color = color;
                return appearance;
            };
            auto makeConfigSkin = [font = makeFont(), makeAppearance](float textureScale, xx::RGBA8 backgroundColor) {
                auto result = xx::MakeShared<xx::Skin>();
                // Leave Skin::font empty: composed controls must supply their own font.
                result->labelButton.normal.font = result->labelButton.highlight.font = font;
                result->imageLabelButton.normal.font = result->imageLabelButton.highlight.font = font;
                result->checkBox.font = font;
                result->dropDownList.normal.font = result->dropDownList.highlight.font = font;
                result->dropDownListItem.normal.font = result->dropDownListItem.highlight.font = font;
                result->slider.font = font;
                result->labelButton.normal.paddings = result->labelButton.highlight.paddings = { 20, 40, 20, 40 };
                result->imageLabelButton.normal.paddings = result->imageLabelButton.highlight.paddings = { 20, 40, 20, 40 };
                result->checkBox.paddings = { 20, 40, 20, 40 };
                result->dropDownList.normal.paddings = result->dropDownList.highlight.paddings = { 20, 40, 20, 40 };
                result->dropDownListItem.normal.paddings = result->dropDownListItem.highlight.paddings = { 20, 40, 20, 40 };
                result->slider.paddings = { 20, 40, 20, 40 };
                result->dropDownListItem.normal.textColor = result->dropDownListItem.highlight.textColor = xx::RGBA8_White;
                result->dropDownListItem.normal.markerColor = result->dropDownListItem.highlight.markerColor = xx::RGBA8_White;
                result->dropDownListItem.normal.selectedMarkerColor = result->dropDownListItem.highlight.selectedMarkerColor = xx::RGBA8_Green;
                auto initAppearance = [textureScale, makeAppearance](xx::S9Cfg& appearance) {
                    appearance = makeAppearance(textureScale, xx::RGBA8_White);
                };
                auto initButton = [&](auto& cfg) {
                    initAppearance(cfg.normal.background);
                    initAppearance(cfg.highlight.background);
                    cfg.normal.background.color = xx::RGBA8_Red;
                    cfg.highlight.background.color = xx::RGBA8_Green;
                };
                initButton(result->labelButton);
                initButton(result->imageButton);
                initButton(result->imageLabelButton);
                initAppearance(result->checkBox.background);
                initButton(result->dropDownList);
                initAppearance(result->slider.background);
                initAppearance(result->dropDownList.normal.popup);
                initAppearance(result->slider.bar);
                initAppearance(result->slider.block);
                initAppearance(result->scrollView.normal.background);
                result->dropDownList.normal.popup.color = backgroundColor;
                result->scrollView.normal.background.color = backgroundColor;
                result->scrollView.normal.backgroundPaddings = { 4, 4, 4, 4 };
                result->slider.bar.color = xx::RGBA8_Blue;
                result->slider.block.color = xx::RGBA8_Yellow;
                xx::Frame icon;
                icon.uvRect = { 0, 0, 8, 8 };
                result->checkBox.icon0 = result->checkBox.icon1 = icon;
                result->dropDownList.normal.icon = icon;
                result->dropDownListItem.normal.icon = result->dropDownListItem.highlight.icon = icon;
                result->dropDownList.highlight.icon = icon;
                result->dropDownList.highlight.popup = result->dropDownList.normal.popup;
                auto initDark = [](auto& states) {
                    states.dark = states.normal;
                    states.dark.colorplus = 0.5f;
                };
                initDark(result->labelButton);
                initDark(result->imageButton);
                initDark(result->imageLabelButton);
                initDark(result->dropDownList);
                initDark(result->dropDownListItem);
                result->scrollView.highlight = result->scrollView.normal;
                initDark(result->scrollView);
                return result;
            };
            auto firstSkin = makeConfigSkin(1, xx::RGBA8_Red);
            auto secondSkin = makeConfigSkin(2, xx::RGBA8_Blue);
            firstSkin->labelButton.normal.font = makeFont(24);
            firstSkin->imageLabelButton.normal.font = makeFont(28);
            firstSkin->checkBox.font = makeFont(36);
            firstSkin->dropDownList.normal.font = makeFont(40);
            firstSkin->dropDownListItem.normal.font = makeFont(44);
            firstSkin->slider.font = makeFont(48);
            firstSkin->labelButton.normal.paddings = { 2, 4, 6, 8 };
            firstSkin->imageLabelButton.normal.paddings = { 6, 8, 10, 12 };
            firstSkin->checkBox.paddings = { 3, 5, 7, 9 };
            firstSkin->dropDownList.normal.paddings = { 4, 6, 8, 10 };
            firstSkin->labelButton.normal.background.color = xx::RGBA8_Yellow;
            firstSkin->imageButton.normal.background.color = xx::RGBA8_Blue;
            firstSkin->imageLabelButton.normal.background.color = xx::RGBA8_White;
            firstSkin->checkBox.background.color = xx::RGBA8_Green;
            firstSkin->dropDownList.normal.background.color = xx::RGBA8_Yellow;
            firstSkin->labelButton.highlight.background.color = xx::RGBA8_Blue;
            firstSkin->imageButton.highlight.background.color = xx::RGBA8_Yellow;
            firstSkin->imageLabelButton.highlight.background.color = xx::RGBA8_Red;
            firstSkin->checkBox.onStateChanged = [](xx::CheckBox& b, xx::UIState state) {
                bool highlight = state == xx::UIState::Highlight;
                b.RefBackground().s9.color = highlight ? xx::RGBA8_White : xx::RGBA8_Green;
                b.icon0.uvRect = highlight ? xx::UVRect{ 32, 0, 16, 8 } : xx::UVRect{ 0, 0, 8, 8 };
                b.icon1.uvRect = highlight ? xx::UVRect{ 48, 0, 16, 8 } : xx::UVRect{ 0, 0, 8, 8 };
                b.RefCheckMark().size = highlight ? 86.f : 90.f;
                b.RefText().position = highlight ? xx::XY{ 11, 9 } : xx::XY{ 9, 7 };
            };
            firstSkin->dropDownList.highlight.background.color = xx::RGBA8_Blue;
            firstSkin->slider.onStateChanged = [](xx::Slider& s, xx::UIState state) {
                bool highlight = state == xx::UIState::Highlight;
                s.RefBackground().s9.color = highlight ? xx::RGBA8_Yellow : xx::RGBA8_Red;
                s.RefFill().s9.color = highlight ? xx::RGBA8_Green : xx::RGBA8_Blue;
                s.RefThumb().s9.color = highlight ? xx::RGBA8_Red : xx::RGBA8_Yellow;
                s.RefCaption().position = highlight ? xx::XY{ 8, 6 } : xx::XY{ 40, 20 };
            };
            secondSkin->slider.bar.color = xx::RGBA8_Green;
            secondSkin->slider.block.color = xx::RGBA8_Blue;
            game.defaultSkin = firstSkin;
            auto configRoot = xx::MakeShared<xx::Node>();
            configRoot->InitRoot(1);

            {
                auto presetSkin = makeConfigSkin(3, xx::RGBA8_Blue);
                presetSkin->font = makeFont(18);
                presetSkin->slider.bar.color = xx::RGBA8_Green;
                presetSkin->dropDownList.normal.background.color = xx::RGBA8_Green;
                auto presetAppearance = makeAppearance(3, xx::RGBA8_Blue);
                auto presetLabel = configRoot->Make<xx::Label>();
                auto presetScale9 = configRoot->Make<xx::Scale9>();
                auto presetButton = configRoot->Make<xx::Button>();
                auto presetSlider = configRoot->Make<xx::Slider>();
                auto presetDropdown = configRoot->Make<xx::DropDownList>();
                for (xx::Node* node : { static_cast<xx::Node*>(presetLabel.pointer),
                    static_cast<xx::Node*>(presetScale9.pointer), static_cast<xx::Node*>(presetButton.pointer),
                    static_cast<xx::Node*>(presetSlider.pointer), static_cast<xx::Node*>(presetDropdown.pointer) }) {
                    node->SetSkin(presetSkin);
                }
                presetDropdown->items.Emplace(U"A");
                for (int pass = 0; pass < 2; ++pass) {
                    presetButton->Clear();
                    presetSlider->Clear();
                    presetDropdown->Clear();
                    presetLabel->Init(1, 0, 0, 20).SetText("A");
                    presetScale9->Init(1, 0, 0, { 100, 80 }, presetAppearance.frame, presetAppearance.center,
                        presetAppearance.textureScale, presetAppearance.color);
                    presetButton->Init(1, 0, 0, { 100, 80 });
                    presetSlider->Init(1, 0, 0, 100, 20, 100, 20, 0);
                    presetDropdown->InitBegin(1, 0, 0, { 200, 100 });
                    presetDropdown->InitEnd();
                    check(presetLabel->skin == presetSkin && presetScale9->skin == presetSkin
                        && presetButton->skin == presetSkin && presetSlider->skin == presetSkin
                        && presetDropdown->skin == presetSkin && game.defaultSkin == firstSkin
                        && presetLabel->bmf == presetSkin->font
                        && presetScale9->s9.color == xx::RGBA8_Blue && presetScale9->s9.texScale == xx::XY{ 3, 3 }
                        && presetButton->children.Empty()
                        && presetSlider->RefFill().s9.color == xx::RGBA8_Green
                        && presetSlider->RefCaption().bmf == presetSkin->slider.font
                        && presetDropdown->RefBackground().s9.color == xx::RGBA8_Green
                        && presetDropdown->RefSelectedText().bmf == presetSkin->dropDownList.normal.font,
                        pass == 0 ? "Init preserves preselected skins and applies the supplied drawing inputs"
                            : "repeated Init preserves the explicitly selected skin and styling");
                }
            }

            auto labelButton = configRoot->Make<xx::LabelButton>();
            labelButton->Init(1, 0, 0, 20).SetTextFTR("AA");
            auto imageButton = configRoot->Make<xx::ImageButton>();
            auto icon = firstSkin->dropDownList.normal.icon;
            imageButton->Init(1, 0, 0, 3, icon, { 16, 16 });
            auto imageLabelButton = configRoot->Make<xx::ImageLabelButton>();
            imageLabelButton->Init(1, 0, 0, 20).SetIcon(icon, { 16, 16 }, { 12, 12 }).SetText("A");
            auto checkbox = configRoot->Make<xx::CheckBox>();
            checkbox->Init(1, 0, 0, { 200, 100 }, false).SetText("A");
            {
                auto local = configRoot->Make<xx::CheckBox>();
                local->BeginInit(4, 0, 0, { 120, 20 }, false);
                local->icon0.uvRect = { 0, 0, 8, 8 };
                local->icon1.uvRect = { 8, 0, 8, 16 };
                auto& mark = local->RefCheckMark();
                mark.position.x -= 2;
                mark.size = { 16, 12 };
                mark.color = xx::RGBA8_Green;
                mark.z = 9;
                auto& label = local->RefText();
                label.bmf = makeFont(24);
                label.fontSize = 12;
                label.text = U"A";
                label.z = 10;
                auto& bg = local->RefBackground();
                bg.Set(makeAppearance(1, xx::RGBA8_Blue));
                bg.visible = false;
                label.colorplus = 0;
                local->onStateChanged = [](xx::CheckBox& box, xx::UIState state) {
                    box.RefBackground().visible = state == xx::UIState::Highlight;
                    box.RefCheckMark().colorplus = state == xx::UIState::Disabled ? .5f : 1.f;
                    ++box.RefText().colorplus;  // Count transitions independently from clicks.
                };
                int changes{};
                local->onValueChanged = [&](int32_t) { ++changes; };
                check(local->indexAtUiGrid == -1 && label.chars.Empty() && label.colorplus == 0,
                    "BeginInit exposes checkbox parts before layout and hit registration");
                local->Commit();
                check(local->indexAtUiGrid != -1 && changes == 0 && !bg.visible && bg.z == 4 && label.colorplus == 1
                    && label.chars.len == 1 && label.baseScale == .5f && mark.fixedScale == xx::XY{ 1.5f, 1.5f },
                    "checkbox Commit applies its initial state exactly once without a value change");
                local->SetFocus();
                configRoot->FillTransRecursive();
                local->onClicked();
                check(local->value && changes == 1 && mark.frame.uvRect.x == 8
                    && mark.fixedScale == xx::XY{ .75f, .75f } && bg.visible && label.colorplus == 2,
                    "checking changes the frame and scale without repeating the state callback");
                local->LostFocus();
                local->Resize(1.5f);
                local->SetEnabledRecursive(false);
                local->FillTransRecursive();
                local->onClicked();
                check(local->value && changes == 1 && !bg.visible && bg.s9.color == xx::RGBA8_Blue
                    && label.colorplus == 4 && mark.colorplus == .5f && label.z == 10 && mark.z == 9 && mark.color == xx::RGBA8_Green
                    && mark.position == xx::XY{ 118, 0 } && mark.worldSize == xx::XY{ 24, 18 },
                    "checkbox preserves local styling through focus loss, resize and a disabled click");
                local->SetEnabledRecursive(true);
                local->onClicked();
                check(!local->value && changes == 2 && mark.frame.uvRect.x == 0 && mark.fixedScale.x == 1.5f
                    && label.colorplus == 5 && mark.colorplus == 1.f,
                    "re-enabling and unchecking restore the normal state once and emit one value change");
                local->SwapRemove();
            }
            {
                auto local = configRoot->Make<xx::CheckBox>();
                auto preset = firstSkin->checkBox;
                preset.onStateChanged = nullptr;
                local->BeginInit(4, 0, 0, { 200, 100 }, true).SetDefaults(preset);
                local->RefCheckMark().z = 22;
                local->Commit();
                preset.icon1.uvRect.x = 42;
                local->SetSkin(secondSkin);
                local->FillTransRecursive();
                check(!local->onStateChanged && local->RefCheckMark().z == 22 && local->RefCheckMark().frame.uvRect.x == 0
                    && local->RefText().bmf == preset.font && local->RefText().position == xx::XY{ 9, 7 }
                    && local->RefBackground().s9.color == xx::RGBA8_Green,
                    "checkbox SetDefaults copies one preset and preserves subsequent local overrides");
                local->SwapRemove();
            }
            auto styledSlider = configRoot->Make<xx::Slider>();
            styledSlider->Init(1, 0, 0, 100, 20, 100, 20, 0);
            check(styledSlider->RefFill().size.x == 5,
                "slider starts with the current skin's minimum bar width");
            {
                auto local = configRoot->Make<xx::Slider>();
                local->BeginInit(4, 0, 0, 20, 5, 92, 45, .5);
                auto& track = local->RefBackground();
                auto& fill = local->RefFill();
                auto& thumb = local->RefThumb();
                auto& label = local->RefValueText();
                track.Set(makeAppearance(1, xx::RGBA8_Blue));
                track.size = { 100, 8 };
                fill.position.x -= 2;
                fill.size.y = 4;
                thumb.size = 12;
                label.z = 10;
                label.bmf = makeFont(24);
                label.fontSize = 12;
                label.color = xx::RGBA8_Green;
                int formats{}, changes{};
                local->valueToString = [&](double v) {
                    ++formats;
                    return v == .5 ? std::string("默认") : std::format("{}%", std::lround(v * 100));
                };
                local->onStateChanged = [](xx::Slider& s, xx::UIState state) {
                    s.RefFill().s9.colorplus = state == xx::UIState::Highlight ? 1.25f : 1.f;
                };
                local->onChanged = [&](double) { ++changes; };
                check(local->indexAtUiGrid == -1 && formats == 0, "BeginInit exposes children before layout and hit registration");
                local->Commit();
                check(local->indexAtUiGrid != -1 && changes == 0 && formats == 1
                    && label.text == U"默认" && label.baseScale == .5f && track.z == 4 && fill.z == 5
                    && thumb.z == 6 && label.z == 10 && thumb.position == xx::XY{ 51, 10 } && fill.size == xx::XY{ 48, 4 },
                    "Commit lays out independent slider layers and UTF-8 text without firing a change");
                local->SetFocus();
                configRoot->FillTransRecursive();
                check(formats == 1 && fill.s9.colorplus == 1.25f && label.color == xx::RGBA8_Green,
                    "slider focus and parent layout preserve local styling and skip unchanged formatting");
                local->SetValueEx(0);
                check(changes == 1 && label.text == U"0%" && fill.size.x == 2 && thumb.position.x == 5,
                    "a zero slider value retains the explicit fill outset");
                local->LostFocus();
                local->SetValueEx(1);
                local->Resize(1.5f);
                check(changes == 2 && formats == 3 && label.text == U"100%" && label.z == 10
                    && fill.size == xx::XY{ 94, 4 } && fill.s9.colorplus == 1.f && thumb.position.x == 97
                    && thumb.worldSize == xx::XY{ 18, 18 } && track.s9.color == xx::RGBA8_Blue
                    && track.worldSize == xx::XY{ 150, 12 } && styledSlider->RefFill().size.x == 5,
                    "custom slider geometry survives release, endpoint changes and scaling independently of shared defaults");
                local->SwapRemove();
            }
            {
                auto bare = configRoot->Make<xx::Slider>();
                bare->BeginInit(4, 0, 0, 20, 0, 100, 0, 0);
                auto appearance = makeAppearance(1, xx::RGBA8_White);
                appearance.frame.tex = xx::MakeShared<xx::GLTexture>();
                auto& fill = bare->RefFill();
                fill.Set(appearance);
                fill.size.y = 4;
                bare->Commit();
                auto empty = !fill.s9.cacheValid && fill.visible && bare->RefValueText().text.empty();
                bare->SetValue(.25).Commit();
                check(!bare->onStateChanged && empty && fill.s9.cacheValid && fill.size.x == 25 && fill.visible,
                    "a slider without labels skips a zero-width nine-slice fill and restores it on change");
                bare->SwapRemove();
            }
            {
                auto local = configRoot->Make<xx::Slider>();
                xx::UIDefaults defaults;
                defaults.slider = firstSkin->slider;
                local->BeginInit(1, 0, 0, 100, 20, 100, 20, 0).SetDefaults(defaults.slider);
                local->RefCaption().text = U"A";
                local->RefThumb().z = 31;
                local->Commit();
                defaults.slider.onStateChanged = nullptr;
                defaults.slider.bar.textureScale = 4;
                local->focused = true;
                local->FillTransRecursive();
                check(local->RefFill().size.x == 5 && local->RefFill().s9.color == xx::RGBA8_Green
                    && local->RefThumb().z == 31 && local->RefCaption().chars.len == 1,
                    "SetDefaults copies the slider preset and callback while preserving subsequent local overrides");
                local->SwapRemove();
            }
            {
                // Custom layout overrides remain supported for existing controls.
                struct CompactSlider : xx::Slider {
                    void ApplyLayout() override {
                        Slider::ApplyLayout();
                        if (children.len >= 5) RefThumb().size = 12;
                    }
                };
                auto compact = configRoot->Make<CompactSlider>();
                compact->Init(1, 0, 0, 100, 20, 100, 20, 0);
                xx::Slider* slider = compact.pointer;
                slider->onChanged = [](double) {};
                slider->SetValueEx(0.75);
                configRoot->FillTransRecursive();
                check(slider->skin == styledSlider->skin && slider->RefThumb().position == xx::XY{ 95, 50 }
                    && slider->RefThumb().worldSize == xx::XY{ 12, 12 }
                    && styledSlider->RefThumb().worldSize != slider->RefThumb().worldSize,
                    "a derived Slider keeps its own layout across value and parent updates with a shared skin");
                compact->SwapRemove();
            }
            auto dropdown = configRoot->Make<xx::DropDownList>();
            dropdown->InitBegin(1, 0, 0, { 200, 100 });
            dropdown->items.Emplace(U"A");
            dropdown->InitEnd();
            check(labelButton->skin == firstSkin && imageButton->skin == firstSkin
                && imageLabelButton->skin == firstSkin && checkbox->skin == firstSkin
                && styledSlider->skin == firstSkin && dropdown->skin == firstSkin,
                "each control retains the default Shared Skin captured during construction");
            check(!firstSkin->font
                && labelButton->RefText().bmf == firstSkin->labelButton.normal.font
                && imageLabelButton->RefText().bmf == firstSkin->imageLabelButton.normal.font
                && checkbox->RefText().bmf == firstSkin->checkBox.font
                && dropdown->RefSelectedText().bmf == firstSkin->dropDownList.normal.font
                && styledSlider->RefCaption().bmf == firstSkin->slider.font
                && styledSlider->RefValueText().bmf == firstSkin->slider.font,
                "composed controls use their own fonts without requiring the Skin default font");
            check(labelButton->RefText().position == xx::XY{ 8, 6 }
                && imageLabelButton->RefText().position.y == 10
                && checkbox->RefText().position == xx::XY{ 9, 7 }
                && dropdown->RefSelectedText().position == xx::XY{ 10, 8 }
                && styledSlider->RefCaption().position == xx::XY{ 40, 20 }
                && labelButton->RefBackground().s9.color == xx::RGBA8_Yellow
                && imageButton->RefBackground().s9.color == xx::RGBA8_Blue
                && imageLabelButton->RefBackground().s9.color == xx::RGBA8_White
                && checkbox->RefBackground().s9.color == xx::RGBA8_Green
                && dropdown->RefBackground().s9.color == xx::RGBA8_Yellow
                && styledSlider->RefBackground().s9.color == xx::RGBA8_Red,
                "each control applies independent paddings and backgrounds");
            auto fixedLabelButton = configRoot->Make<xx::LabelButton>();
            fixedLabelButton->Init(1, 0, 0, 0, { 200, 80 }).SetTextFTR("A");
            auto fixedImageLabelButton = configRoot->Make<xx::ImageLabelButton>();
            fixedImageLabelButton->Init(1, 0, 0, 0, 0, { 200, 80 }).SetIcon(icon, { 16, 16 }, { 12, 12 }).SetText("A");
            check(fixedLabelButton->RefText().fontSize == 72
                && fixedImageLabelButton->RefText().fontSize == 64
                && fixedLabelButton->size == xx::XY{ 200, 80 }
                && fixedImageLabelButton->size == xx::XY{ 200, 80 },
                "fixed-size text buttons derive font size from their height and own paddings");
            auto delayedImageLabelButton = configRoot->Make<xx::ImageLabelButton>();
            delayedImageLabelButton->Init(1, 0, 0, 20).SetIcon(icon, { 16, 16 }, { 12, 12 });
            auto highlightIs = [&](xx::InteractionNode* control, xx::Scale9& background, xx::RGBA8 expected) {
                control->selected = true;
                control->FillTransRecursive();
                auto matches = background.s9.color == expected;
                control->selected = false;
                control->FillTransRecursive();
                return matches;
            };
            check(highlightIs(labelButton.pointer, labelButton->RefBackground(), xx::RGBA8_Blue)
                && highlightIs(imageButton.pointer, imageButton->RefBackground(), xx::RGBA8_Yellow)
                && highlightIs(imageLabelButton.pointer, imageLabelButton->RefBackground(), xx::RGBA8_Red)
                && highlightIs(checkbox.pointer, checkbox->RefBackground(), xx::RGBA8_White)
                && highlightIs(dropdown.pointer, dropdown->RefBackground(), xx::RGBA8_Blue)
                && highlightIs(styledSlider.pointer, styledSlider->RefBackground(), xx::RGBA8_Yellow),
                "each control applies its own highlighted background through InteractionNode");

            auto stateFont = makeFont(40);
            stateFont->charArray['A'].x = 23;
            stateFont->charArray['A'].width = 13;
            stateFont->charArray['A'].xadvance = 18;
            firstSkin->labelButton.highlight.font = stateFont;
            firstSkin->labelButton.highlight.paddings = { 7, 11, 13, 17 };
            {
                auto deferredSkin = xx::MakeShared<xx::Skin>();
                deferredSkin->labelButton = firstSkin->labelButton;
                auto& normal = deferredSkin->labelButton.normal;
                normal.background.frame.tex = xx::MakeShared<xx::GLTexture>();
                normal.colorplus = 0.9f;
                auto& dark = deferredSkin->labelButton.dark;
                dark = normal;
                dark.font = stateFont;
                dark.paddings = { 7, 11, 13, 17 };
                dark.background.color = xx::RGBA8_Red;
                dark.colorplus = 0.25f;
                auto stateRoot = configRoot->Make<xx::Node>();
                stateRoot->Init(1, { 300, -300 }, 0, { 2, 3 });
                auto control = stateRoot->Make<LayoutProbe<xx::LabelButton>>();
                control->SetSkin(deferredSkin);
                control->Init(1, { 30, 40 }, 0.5f, 20).SetTextFTR("AA");
                auto& label = control->RefText();
                auto& background = control->RefBackground();
                auto normalSize = control->size;
                auto normalMin = control->worldMinXY;
                auto normalLabelMin = label.worldMinXY;
                auto normalCachedQuad = background.s9.cachedQuads[0];
                auto normalGrid = game.uiGrid.NodeAt(control->indexAtUiGrid).aabb;
                auto layoutCalls = control->layoutCalls;
                stateRoot->SetEnabledRecursive(false);
                check(!stateRoot->enabled && !control->enabled && !label.enabled && !background.enabled
                    && control->layoutCalls == layoutCalls
                    && control->size == normalSize && control->worldMinXY == normalMin
                    && label.worldMinXY == normalLabelMin && label.bmf == normal.font
                    && background.s9.cacheValid && background.s9.colorplus == normal.colorplus
                    && background.s9.cachedQuads[0].pos == normalCachedQuad.pos
                    && background.s9.cachedQuads[0].color == normalCachedQuad.color
                    && background.s9.cachedQuads[0].colorplus == normalCachedQuad.colorplus
                    && game.uiGrid.NodeAt(control->indexAtUiGrid).aabb.from == normalGrid.from
                    && game.uiGrid.NodeAt(control->indexAtUiGrid).aabb.to == normalGrid.to,
                    "SetEnabledRecursive changes flags throughout the subtree without skin, geometry, cache or grid updates");

                auto closeXY = [](xx::XY a, xx::XY b) {
                    return std::abs(a.x - b.x) < 0.001f && std::abs(a.y - b.y) < 0.001f;
                };
                auto gridMatchesControl = [&] {
                    if (control->indexAtUiGrid == -1) return false;
                    auto const& aabb = game.uiGrid.NodeAt(control->indexAtUiGrid).aabb;
                    auto halfWorld = game.uiGrid.worldSize * 0.5f;
                    return closeXY(aabb.from, control->worldMinXY + halfWorld)
                        && closeXY(aabb.to, control->worldMaxXY + halfWorld);
                };
                control->FillTrans();
                check(control->layoutCalls == layoutCalls + 1
                    && label.bmf == dark.font && label.position == dark.paddings.LeftBottom()
                    && control->size != normalSize
                    && closeXY(control->worldMinXY,
                        stateRoot->trans()(control->position - control->anchor * control->size))
                    && gridMatchesControl(),
                    "FillTrans applies the dark font and auto size before computing anchored bounds and the input grid");

                auto descendantsMatchControl = [&] {
                    auto const& topRight = background.s9.cachedQuads[2];
                    auto cachedMax = topRight.pos + xx::XY{
                        topRight.texRect.w * topRight.scale.x, topRight.texRect.h * topRight.scale.y };
                    return closeXY(label.worldMinXY, control->trans()(label.position))
                        && closeXY(background.worldMinXY, control->worldMinXY)
                        && closeXY(background.s9.cachedQuads[6].pos, control->worldMinXY)
                        && closeXY(cachedMax, control->worldMaxXY);
                };
                stateRoot->FillTransRecursive();
                check(control->layoutCalls == layoutCalls + 2
                    && background.s9.cacheValid && background.s9.color == dark.background.color
                    && background.s9.cachedQuads[0].colorplus == dark.colorplus
                    && descendantsMatchControl() && gridMatchesControl(),
                    "FillTransRecursive refreshes descendant positions and drawing caches using the new parent bounds");

                auto darkSize = control->size;
                auto darkCachedPosition = background.s9.cachedQuads[0].pos;
                stateRoot->SetEnabledRecursive(true);
                auto restoreDeferred = control->enabled && label.enabled && background.enabled
                    && control->layoutCalls == layoutCalls + 2 && control->size == darkSize
                    && background.s9.cachedQuads[0].pos == darkCachedPosition
                    && background.s9.cachedQuads[0].colorplus == dark.colorplus;
                stateRoot->FillTransRecursive();
                check(restoreDeferred && control->layoutCalls == layoutCalls + 3
                    && label.bmf == normal.font && control->size == normalSize
                    && closeXY(control->worldMinXY, normalMin)
                    && background.s9.cachedQuads[0].colorplus == normal.colorplus
                    && descendantsMatchControl() && gridMatchesControl(),
                    "re-enabling also defers appearance until FillTransRecursive restores the normal layout and caches");
            }
            auto normalLabelSize = labelButton->size;
            labelButton->focused = true;
            labelButton->FillTransRecursive();
            auto& stateLabel = labelButton->RefText();
            check(stateLabel.bmf == stateFont && stateLabel.chars.len == 2
                && stateLabel.chars[0].uvRect.x == 23
                && stateLabel.position == xx::XY{ 17, 13 }
                && stateLabel.size.x == 18.f
                && labelButton->size == (stateLabel.scale * stateLabel.size) + firstSkin->labelButton.highlight.paddings.Total(),
                "highlight switches the entire text-button style and rebuilds cached glyphs and layout");
            labelButton->focused = false;
            labelButton->FillTransRecursive();
            check(stateLabel.bmf == firstSkin->labelButton.normal.font
                && stateLabel.chars[0].uvRect.x == 0
                && stateLabel.position == xx::XY{ 8, 6 }
                && labelButton->size == normalLabelSize,
                "leaving highlight restores the normal font glyphs paddings and auto size");
            fixedLabelButton->focused = true;
            fixedLabelButton->FillTransRecursive();
            check(fixedLabelButton->RefText().fontSize == 60
                && fixedLabelButton->size == xx::XY{ 200, 80 },
                "fixed-height button derives its highlighted font size from highlighted paddings");
            fixedLabelButton->focused = false;
            fixedLabelButton->FillTransRecursive();
            check(fixedLabelButton->RefText().fontSize == 72,
                "fixed-height button restores its normal font size after highlight");

            firstSkin->imageLabelButton.highlight.font = stateFont;
            firstSkin->imageLabelButton.highlight.paddings = { 5, 7, 9, 11 };
            auto normalImageTextPosition = imageLabelButton->RefText().position;
            imageLabelButton->focused = true;
            imageLabelButton->FillTransRecursive();
            check(imageLabelButton->RefText().bmf == stateFont
                && imageLabelButton->RefText().chars[0].uvRect.x == 23
                && imageLabelButton->RefText().position == xx::XY{ 25, 9 },
                "image text button refreshes its font and automatic image margin for highlight");
            imageLabelButton->focused = false;
            imageLabelButton->FillTransRecursive();
            check(imageLabelButton->RefText().position == normalImageTextPosition,
                "image text button restores its automatic normal margin on mouse leave");

            firstSkin->checkBox.onStateChanged = nullptr;
            firstSkin->checkBox.icon1.uvRect.x = 99;
            checkbox->RefCheckMark().z = 17;
            checkbox->focused = true;
            checkbox->FillTransRecursive();
            check(!checkbox->value && checkbox->RefCheckMark().frame.uvRect.x == 32
                && checkbox->RefCheckMark().size == xx::XY{ 86, 86 }
                && std::abs(checkbox->RefCheckMark().fixedScale.x - 86.f / 16.f) < 0.001f
                && checkbox->RefText().position == xx::XY{ 11, 9 }
                && checkbox->RefText().bmf == firstSkin->checkBox.font && checkbox->RefCheckMark().z == 17,
                "checkbox uses its copied callback for the unchecked frame and preserves local z and font");
            checkbox->onValueChanged = [](int32_t) {};
            checkbox->onClicked();
            check(checkbox->value && checkbox->RefCheckMark().frame.uvRect.x == 48,
                "checkbox checked value selects the highlighted checked icon independently of hover");
            checkbox->focused = false;
            checkbox->FillTransRecursive();
            check(checkbox->value && checkbox->RefCheckMark().frame.uvRect.x == 0
                && checkbox->RefCheckMark().frame.uvRect.w == 8
                && checkbox->RefText().bmf == firstSkin->checkBox.font && checkbox->RefCheckMark().z == 17,
                "leaving checkbox hover restores normal assets while preserving checked value");

            firstSkin->dropDownList.highlight.font = stateFont;
            firstSkin->dropDownList.highlight.paddings = { 5, 7, 9, 11 };
            firstSkin->dropDownList.highlight.icon.uvRect = { 64, 0, 16, 8 };
            dropdown->focused = true;
            dropdown->FillTransRecursive();
            check(dropdown->RefArrow().frame.uvRect.x == 64
                && dropdown->RefArrow().position == xx::XY{ 193, 9 }
                && dropdown->RefSelectedText().bmf == stateFont
                && dropdown->RefSelectedText().chars[0].uvRect.x == 23
                && dropdown->RefSelectedText().position == xx::XY{ 11, 9 },
                "dropdown hover switches arrow font glyphs and paddings with its background");
            dropdown->focused = false;
            dropdown->FillTransRecursive();
            check(dropdown->RefArrow().frame.uvRect.x == 0
                && dropdown->RefSelectedText().position == xx::XY{ 10, 8 }
                && dropdown->RefSelectedText().bmf == firstSkin->dropDownList.normal.font,
                "dropdown mouse leave restores its complete normal style");

            firstSkin->slider.onStateChanged = nullptr;
            styledSlider->RefThumb().z = 19;
            styledSlider->RefThumb().size = 10;
            styledSlider->focused = true;
            styledSlider->FillTransRecursive();
            check(styledSlider->RefFill().size.x == 5
                && styledSlider->RefFill().s9.color == xx::RGBA8_Green
                && styledSlider->RefThumb().s9.color == xx::RGBA8_Red
                && styledSlider->RefCaption().bmf == firstSkin->slider.font
                && styledSlider->RefCaption().position == xx::XY{ 8, 6 },
                "slider uses its copied callback and retains the initial font and minimum fill width");
            styledSlider->SetValue(.5).FillTransRecursive();
            check(styledSlider->RefFill().size.x == 50 && styledSlider->RefThumb().position.x == 70
                && styledSlider->RefThumb().s9.color == xx::RGBA8_Red && styledSlider->RefThumb().z == 19
                && styledSlider->RefThumb().size == xx::XY{ 10, 10 },
                "slider value updates preserve highlight and custom thumb geometry");
            styledSlider->focused = false;
            styledSlider->SetValue(0).FillTransRecursive();
            check(styledSlider->RefFill().size.x == 5
                && styledSlider->RefFill().s9.color == xx::RGBA8_Blue
                && styledSlider->RefThumb().s9.color == xx::RGBA8_Yellow
                && styledSlider->RefCaption().position == xx::XY{ 40, 20 },
                "slider mouse leave restores its normal bar block geometry and paddings");

            styledSlider->SetSkin(secondSkin);
            styledSlider->FillTransRecursive();
            check(styledSlider->RefFill().size.x == 5 && styledSlider->RefFill().s9.color == xx::RGBA8_Blue
                && styledSlider->RefCaption().bmf == firstSkin->slider.font && styledSlider->onStateChanged,
                "assigning a skin after Init leaves the slider's drawing inputs and callback intact");
            styledSlider->SetDefaults(secondSkin->slider).Commit();
            check(!styledSlider->onStateChanged && styledSlider->RefFill().size.x == 9
                && styledSlider->RefFill().s9.color == xx::RGBA8_Green
                && styledSlider->RefThumb().s9.color == xx::RGBA8_Blue
                && styledSlider->RefCaption().bmf == secondSkin->slider.font
                && styledSlider->RefBackground().s9.color == secondSkin->slider.background.color,
                "explicit SetDefaults replaces slider geometry, font and callback");
            styledSlider->SetSkin(firstSkin);
            styledSlider->SetDefaults(firstSkin->slider).Commit();

            auto layoutTarget = configRoot->Make<xx::Node>();
            auto layoutFont = makeFont();
            xx::Layouter layout;
            layout.SetFont(layoutFont).InitBegin(layoutTarget, 1, 0, 0, 200).Text(U"AA", 20).InitEnd();
            check(layoutTarget->At<xx::Label>(0).bmf == layoutFont && !firstSkin->font,
                "Layouter uses its own font while the Skin's default font is empty");
            auto standaloneFont = makeFont(16);
            firstSkin->font = standaloneFont;
            auto standaloneLabel = configRoot->Make<xx::Label>();
            standaloneLabel->Init(1, 0, 0, 20).SetText("AA");
            auto explicitLabel = configRoot->Make<xx::Label>();
            explicitLabel->Init(1, 0, 0, 20, xx::RGBA8_White, 1, firstSkin->checkBox.font).SetText("AA");
            auto overrideTarget = configRoot->Make<xx::Node>();
            overrideTarget->SetSkin(secondSkin);
            game.defaultSkin = secondSkin;
            layout.InitBegin(overrideTarget, 1, 0, 0, 200)
                .Text(U"AA", 20, 0, xx::RGBA8_White, 1, xx::VAligns::Center, 0, standaloneFont).EndLine()
                .Text(U"AA", 20).InitEnd();
            game.defaultSkin = firstSkin;
            check(standaloneLabel->bmf == standaloneFont
                && explicitLabel->bmf == firstSkin->checkBox.font
                && xx::Label::Calc(20, 200, U"AA").width == standaloneLabel->size.x
                && layoutTarget->At<xx::Label>(0).bmf == layoutFont
                && layoutTarget->At<xx::Label>(0).size.x != standaloneLabel->size.x
                && overrideTarget->At<xx::Label>(0).bmf == standaloneFont
                && overrideTarget->At<xx::Label>(1).bmf == layoutFont
                && layout.bmf == layoutFont
                && labelButton->RefText().bmf == firstSkin->labelButton.normal.font,
                "Layouter keeps its local font across Skin changes and accepts a per-text font override");
            firstSkin->font.Reset();

            auto defaultScale9 = configRoot->Make<xx::Scale9>();
            auto scale9Appearance = makeAppearance(1, xx::RGBA8_Red);
            defaultScale9->Init(1, 0, 0, { 100, 80 }, scale9Appearance.frame, scale9Appearance.center,
                scale9Appearance.textureScale, scale9Appearance.color);
            auto explicitScale9 = configRoot->Make<xx::Scale9>();
            auto explicitFrame = icon;
            explicitScale9->Init(1, 0, 0, { 100, 80 }, explicitFrame, { 1, 1, 4, 4 }, { 4, 5 }, xx::RGBA8_Blue);
            explicitFrame.uvRect.w = 32;
            scale9Appearance.color = xx::RGBA8_Yellow;
            defaultScale9->FillTransRecursive();
            check(defaultScale9->s9.color == xx::RGBA8_Red
                && defaultScale9->s9.center.x == 2 && defaultScale9->s9.center.y == 2
                && defaultScale9->s9.center.w == 2 && defaultScale9->s9.center.h == 2
                && explicitScale9->s9.frame.uvRect.w == 8
                && explicitScale9->s9.texScale == xx::XY{ 4, 5 }
                && explicitScale9->s9.color == xx::RGBA8_Blue,
                "Scale9 copies explicitly supplied drawing parameters as local snapshots");
            defaultScale9->Set(scale9Appearance.frame, scale9Appearance.center,
                scale9Appearance.textureScale, scale9Appearance.color);
            defaultScale9->FillTrans();
            check(defaultScale9->s9.color == xx::RGBA8_Yellow,
                "Scale9 explicitly applies the changed local appearance through Set");

            auto styledScrollView = configRoot->Make<xx::ScrollView>();
            styledScrollView->SetSkin(firstSkin);
            styledScrollView->Init(1, { 20, 30 }, { 0, 1 }, 1, { 100, 80 }, { 160, 120 });
            auto viewBackground = &styledScrollView->RefBackground();
            check(styledScrollView->children[0]->typeId == xx::Node::cTypeId
                && viewBackground->parent.TryGetPointer() == styledScrollView.pointer
                && viewBackground->scissor.TryGetPointer() == styledScrollView.pointer
                && viewBackground->inParentArea == false
                && viewBackground->position == xx::XY{ -4, 84 }
                && viewBackground->size == xx::XY{ 108, 88 }
                && viewBackground->s9.color == xx::RGBA8_Red,
                "ScrollView draws its independently skinned background outside the content clip");
            styledScrollView->SetSkin(secondSkin);
            check(viewBackground->s9.color == xx::RGBA8_Blue
                && viewBackground->size == xx::XY{ 108, 88 },
                "ScrollView background follows the assigned skin");

            {
                auto backgroundSkin = makeConfigSkin(1, xx::RGBA8_Red);
                backgroundSkin->scrollView.normal.colorplus = 0.72f;
                backgroundSkin->scrollView.dark.colorplus = 0.19f;
                auto backgroundRoot = xx::MakeShared<xx::Node>();
                backgroundRoot->InitRoot(1);
                auto child = backgroundRoot->Make<xx::Node>();
                auto grandchild = child->Make<xx::Node>();
                auto sibling = backgroundRoot->Make<xx::Node>();
                xx::Node* stateNodes[]{ backgroundRoot.pointer, child.pointer, grandchild.pointer, sibling.pointer };
                backgroundRoot->SetVisibleRecursive(false);
                backgroundRoot->SetEnabledRecursive(false);
                backgroundRoot->SetAlphaRecursive(0.5f);
                backgroundRoot->SetScissorRecursive(xx::WeakFromThis(backgroundRoot.pointer));
                auto recursiveSettersApplied = true;
                for (auto node : stateNodes) {
                    recursiveSettersApplied = recursiveSettersApplied && !node->visible && !node->enabled
                        && node->alpha == 0.5f && node->scissor.TryGetPointer() == backgroundRoot.pointer;
                }
                backgroundRoot->SetVisibleRecursive(true);
                backgroundRoot->SetEnabledRecursive(true);
                backgroundRoot->SetAlphaRecursive(1.f);
                backgroundRoot->SetScissorRecursive({});
                for (auto node : stateNodes) {
                    recursiveSettersApplied = recursiveSettersApplied && node->visible && node->enabled
                        && node->alpha == 1.f && !node->scissor;
                }
                check(recursiveSettersApplied,
                    "recursive Node setters update the state of the node and every descendant");

                auto backgroundView = backgroundRoot->Make<xx::ScrollView>();
                backgroundView->SetSkin(backgroundSkin);
                backgroundView->Init(3, { 20, 30 }, { 0, 1 }, 1, { 100, 80 }, { 160, 120 });
                auto background = &backgroundView->RefBackground();
                auto initializedBackground = background->s9.color == xx::RGBA8_Red;
                backgroundSkin->scrollView.normal.background.color = xx::RGBA8_Green;
                for (int i = 0; i < 3; ++i) backgroundView->Draw();
                check(initializedBackground && background->s9.color == xx::RGBA8_Red,
                    "ScrollView Draw preserves the background cache until an explicit refresh");
                backgroundView->FillTrans();
                backgroundView->Draw();
                check(background->s9.color == xx::RGBA8_Green,
                    "ScrollView FillTrans explicitly applies background skin edits");

                backgroundRoot->SetAlphaRecursive(0.5f);
                auto recursiveStateUpdated = background->s9.cachedQuads[0].color.a == 255;
                backgroundRoot->FillTransRecursive();
                backgroundView->Draw();
                recursiveStateUpdated = recursiveStateUpdated && background->s9.color.a == 255
                    && background->s9.cachedQuads[0].color.a == 127;
                backgroundRoot->SetEnabledRecursive(false);
                backgroundRoot->FillTransRecursive();
                backgroundView->Draw();
                recursiveStateUpdated = recursiveStateUpdated && background->s9.colorplus == 0.19f;
                backgroundRoot->SetVisibleRecursive(false);
                backgroundRoot->FillTransRecursive();
                backgroundView->Draw();
                recursiveStateUpdated = recursiveStateUpdated && !background->visible;
                backgroundRoot->SetAlphaRecursive(1.f);
                backgroundRoot->SetEnabledRecursive(true);
                backgroundRoot->SetVisibleRecursive(true);
                backgroundRoot->FillTransRecursive();
                backgroundView->Draw();
                check(recursiveStateUpdated && background->s9.color.a == 255
                    && background->s9.cachedQuads[0].color.a == 255
                    && background->s9.colorplus == 0.72f && background->visible,
                    "explicit recursive refresh applies opacity enabled and visible changes to ScrollView backgrounds");

                auto& viewStates = backgroundSkin->scrollView;
                auto originalViewStates = viewStates;
                viewStates.highlight = viewStates.dark = viewStates.normal;
                viewStates.highlight.background.color = xx::RGBA8_Blue;
                viewStates.highlight.backgroundPaddings = { 6, 6, 6, 6 };
                viewStates.highlight.colorplus = 1.2f;
                viewStates.dark.background.color = xx::RGBA8_Yellow;
                viewStates.dark.backgroundPaddings = { 8, 8, 8, 8 };
                viewStates.dark.colorplus = 0.19f;
                auto initViewBars = [](xx::ScrollViewSkin& cfg, float thickness, float opacity, float brightness) {
                    cfg.scrollBarWidth = cfg.scrollBarHeight = thickness;
                    cfg.scrollBarHorizontalAlpha = cfg.scrollBarVerticalAlpha = opacity;
                    cfg.scrollBarTrack = cfg.scrollBarThumb = cfg.background;
                    cfg.scrollBarColorplus = brightness;
                };
                initViewBars(viewStates.normal, 8.f, 0.8f, 0.4f);
                initViewBars(viewStates.highlight, 10.f, 0.6f, 0.7f);
                initViewBars(viewStates.dark, 12.f, 0.3f, 0.2f);
                game.mousePos = backgroundView->trans()({ -20, -20 });
                backgroundView->SetHorizontalScrollBarEnabled().SetVerticalScrollBarEnabled();
                auto refreshViewState = [&] {
                    backgroundView->FillTrans();
                    backgroundView->Update();
                };
                auto viewStateIs = [&](xx::RGBA8 color, xx::XY backgroundSize, float brightness,
                    float thickness, float opacity, float barBrightness) {
                    auto horizontalBar = backgroundView->scrollBars[0].TryGetPointer();
                    auto verticalBar = backgroundView->scrollBars[1].TryGetPointer();
                    return background->s9.color == color && background->size == backgroundSize
                        && background->s9.colorplus == brightness && horizontalBar && verticalBar
                        && !horizontalBar->focused && !verticalBar->focused
                        && std::abs(horizontalBar->size.y - thickness) < 0.001f
                        && std::abs(verticalBar->size.x - thickness) < 0.001f
                        && std::abs(horizontalBar->alpha - opacity) < 0.001f
                        && std::abs(verticalBar->alpha - opacity) < 0.001f
                        && horizontalBar->RefTrack().s9.colorplus == barBrightness
                        && horizontalBar->RefThumb().s9.colorplus == barBrightness
                        && verticalBar->RefTrack().s9.colorplus == barBrightness
                        && verticalBar->RefThumb().s9.colorplus == barBrightness;
                };
                refreshViewState();
                auto completeViewStates = viewStateIs(xx::RGBA8_Green, { 108, 88 }, 0.72f, 8.f, 0.8f, 0.4f);
                backgroundView->selected = true;
                refreshViewState();
                completeViewStates = completeViewStates
                    && viewStateIs(xx::RGBA8_Blue, { 112, 92 }, 1.2f, 10.f, 0.6f, 0.4f);
                auto horizontalBar = backgroundView->scrollBars[0].TryGetPointer();
                auto verticalBar = backgroundView->scrollBars[1].TryGetPointer();
                game.mousePos = horizontalBar->trans()(horizontalBar->size * 0.5f);
                refreshViewState();
                auto independentBarHover = horizontalBar->focused && !verticalBar->focused
                    && horizontalBar->RefTrack().s9.colorplus == 0.7f
                    && verticalBar->RefTrack().s9.colorplus == 0.4f;
                game.mousePos = verticalBar->trans()(verticalBar->size * 0.5f);
                refreshViewState();
                check(independentBarHover && !horizontalBar->focused && verticalBar->focused
                    && horizontalBar->RefTrack().s9.colorplus == 0.4f
                    && verticalBar->RefTrack().s9.colorplus == 0.7f
                    && background->s9.color == xx::RGBA8_Blue
                    && horizontalBar->size.y == 10.f && verticalBar->size.x == 10.f,
                    "selected ScrollView keeps each scrollbar hover appearance independent of the view state");
                game.mousePos = backgroundView->trans()({ -20, -20 });
                backgroundView->focused = true;
                backgroundView->SetEnabledRecursive(false);
                refreshViewState();
                completeViewStates = completeViewStates
                    && viewStateIs(xx::RGBA8_Yellow, { 116, 96 }, 0.19f, 12.f, 0.3f, 0.2f);
                backgroundView->SetEnabledRecursive(true);
                backgroundView->focused = true;
                backgroundView->selected = false;
                refreshViewState();
                completeViewStates = completeViewStates
                    && viewStateIs(xx::RGBA8_Blue, { 112, 92 }, 1.2f, 10.f, 0.6f, 0.4f);
                backgroundView->focused = false;
                refreshViewState();
                check(completeViewStates
                    && viewStateIs(xx::RGBA8_Green, { 108, 88 }, 0.72f, 8.f, 0.8f, 0.4f),
                    "ScrollView states select background scrollbar geometry and opacity while idle bars stay normal and disabled takes precedence");
                backgroundView->SetHorizontalScrollBarEnabled(false).SetVerticalScrollBarEnabled(false);
                viewStates = originalViewStates;

                backgroundView->SetSkin(makeConfigSkin(2, xx::RGBA8_Blue));
                auto immediateUpdates = background->s9.color == xx::RGBA8_Blue;
                backgroundView->Resize({ -10, 40 }, { 2, 3 });
                immediateUpdates = immediateUpdates && background->s9.pos == xx::XY{ -18, -212 };
                backgroundRoot->Resize({ 100, -50 }, { 2, 2 });
                check(immediateUpdates && background->s9.pos == xx::XY{ 64, -474 }
                    && background->s9.size == xx::XY{ 108, 88 }
                    && background->s9.scale == xx::XY{ 4, 6 }
                    && background->s9.texScale == xx::XY{ 2, 2 },
                    "ScrollView skin view and parent transform updates refresh the background immediately");

                auto previousBackground = backgroundView->children[1];
                backgroundView->Init(3, { -10, 40 }, { 0, 1 }, { 2, 3 }, { 100, 80 }, { 160, 120 });
                background = &backgroundView->RefBackground();
                check(backgroundView->children.len == 2
                    && background != previousBackground.pointer
                    && background->s9.pos == xx::XY{ 64, -474 }
                    && background->s9.color == xx::RGBA8_Blue,
                    "ScrollView reinitialization immediately prepares its replacement background");
            }

            auto baseButton = configRoot->Make<xx::Button>();
            baseButton->Init(1, 0, 0, { 100, 80 });
            check(baseButton->children.Empty(), "Button initialization creates no drawing children");
            baseButton->selected = true;
            baseButton->FillTransRecursive();
            baseButton->SetEnabledRecursive(false);
            check(baseButton->children.Empty(), "Button state changes create no drawing children");
            game.defaultSkin = secondSkin;
            secondSkin->dropDownList.normal.popup.color = xx::RGBA8_Yellow;
            secondSkin->dropDownList.normal.popup.textureScale = 3;
            secondSkin->dropDownListItem.normal.font = makeFont(24);
            secondSkin->dropDownListItem.normal.paddings = { 1, 2, 3, 4 };
            secondSkin->dropDownListItem.normal.textColor = xx::RGBA8_Blue;
            secondSkin->dropDownListItem.highlight.textColor = xx::RGBA8_Red;
            secondSkin->dropDownListItem.normal.selectedMarkerColor = xx::RGBA8_Yellow;
            check(defaultScale9->s9.color == xx::RGBA8_Yellow
                && styledSlider->RefFill().s9.color == xx::RGBA8_Blue,
                "replacing the default Skin preserves existing Scale9 and Slider drawing inputs");
            defaultScale9->FillTransRecursive();
            explicitScale9->FillTransRecursive();
            check(defaultScale9->skin == firstSkin && defaultScale9->s9.color == xx::RGBA8_Yellow
                && defaultScale9->s9.texScale == xx::XY{ 1, 1 }
                && explicitScale9->s9.color == xx::RGBA8_Blue
                && explicitScale9->s9.texScale == xx::XY{ 4, 5 },
                "Scale9 retains its captured skin and local appearance after the default is replaced");
            defaultScale9->SetSkin(secondSkin);
            check(defaultScale9->skin == secondSkin && defaultScale9->s9.color == xx::RGBA8_Yellow
                && defaultScale9->s9.texScale == xx::XY{ 1, 1 },
                "SetSkin assigns the skin without changing local drawing inputs");
            auto secondAppearance = makeAppearance(7, xx::RGBA8_White);
            defaultScale9->Set(secondAppearance.frame, secondAppearance.center,
                secondAppearance.textureScale, secondAppearance.color);
            defaultScale9->FillTrans();
            check(defaultScale9->s9.color == xx::RGBA8_White
                && defaultScale9->s9.texScale == xx::XY{ 7, 7 }
                && explicitScale9->s9.color == xx::RGBA8_Blue
                && explicitScale9->s9.texScale == xx::XY{ 4, 5 },
                "Scale9 explicitly applies a new local appearance independently of its assigned skin");
            explicitScale9->Set(explicitFrame, { 1, 1, 4, 4 }, { 2, 4 }, xx::RGBA8_Green);
            explicitScale9->FillTrans();
            check(explicitScale9->s9.frame.uvRect.w == 32
                && explicitScale9->s9.color == xx::RGBA8_Green
                && secondAppearance.color == xx::RGBA8_White && secondAppearance.textureScale == xx::XY{ 7, 7 }
                && defaultScale9->s9.color == xx::RGBA8_White && defaultScale9->s9.texScale == xx::XY{ 7, 7 },
                "explicit Set updates one node without changing another node or its source appearance");
            delayedImageLabelButton->SetText("A");
            check(delayedImageLabelButton->skin == firstSkin
                && delayedImageLabelButton->RefText().bmf == firstSkin->imageLabelButton.normal.font,
                "ImageLabelButton delayed text uses its captured skin");
            delayedImageLabelButton->SetSkin(secondSkin);
            delayedImageLabelButton->SetText("A");
            check(delayedImageLabelButton->RefText().bmf == secondSkin->imageLabelButton.normal.font,
                "ImageLabelButton delayed text follows its explicitly assigned skin");
            labelButton->SetTextFTR("AA");
            check(labelButton->skin == firstSkin
                && labelButton->RefText().bmf == firstSkin->labelButton.normal.font
                && labelButton->size == normalLabelSize,
                "LabelButton text updates retain the captured skin's font paddings and auto size");
            styledSlider->FillTransRecursive();
            check(styledSlider->skin == firstSkin && styledSlider->RefFill().size.x == 5
                && styledSlider->RefFill().s9.color == xx::RGBA8_Blue
                && styledSlider->RefThumb().s9.color == xx::RGBA8_Yellow,
                "slider layout retains its initial geometry and drawing inputs");
            checkbox->SetSkin(secondSkin);
            checkbox->FillTransRecursive();
            check(checkbox->RefText().bmf == firstSkin->checkBox.font && checkbox->onStateChanged
                && checkbox->RefCheckMark().frame.uvRect.x == 0,
                "assigning a skin after Init leaves the checkbox font, icon and callback intact");
            checkbox->SetDefaults(secondSkin->checkBox).Commit();
            check(checkbox->RefText().bmf == secondSkin->checkBox.font && !checkbox->onStateChanged,
                "explicit SetDefaults replaces the checkbox font and callback");
            firstSkin->dropDownList.normal.popup.borderFrame.uvRect = { 73, 0, 48, 48 };
            firstSkin->dropDownList.normal.popup.borderColor = xx::RGBA8_Red;
            dropdown->PopList();
            auto capturedItem = dropdown->ItemsAt(0);
            check(dropdown->skin == firstSkin
                && dropdown->RefPopupBackground().s9.color == firstSkin->dropDownList.normal.popup.color
                && dropdown->RefPopupBackground().s9.texScale.x == 1
                && dropdown->RefPopupBackground().s9.borderFrame.uvRect.x == 73
                && dropdown->RefPopupBackground().s9.borderColor == xx::RGBA8_Red
                && capturedItem->skin == firstSkin
                && capturedItem->RefText().bmf == firstSkin->dropDownListItem.normal.font,
                "delayed dropdown popup and items use the owner's captured skin");
            dropdown->RefPopupDismissArea().onOutsideClicked();
            dropdown->SetSkin(secondSkin);
            dropdown->PopList();
            check(dropdown->RefPopupBackground().s9.color == xx::RGBA8_Yellow
                && dropdown->RefPopupBackground().s9.texScale.x == 3
                && dropdown->RefPopupBackground().s9.borderFrame.uvRect.data == 0,
                "dropdown popup follows the owner's assigned skin independently from Scale9 defaults");
            auto item = dropdown->ItemsAt(0);
            check(item->skin == secondSkin && item->RefText().bmf == secondSkin->dropDownListItem.normal.font
                && item->RefSelectionMarker().position == xx::XY{ 4, 3 }
                && item->RefSelectionMarker().color == xx::RGBA8_Yellow
                && item->RefText().color == xx::RGBA8_Blue,
                "dropdown items use their own font, paddings and marker colors");
            auto& highlightedItem = secondSkin->dropDownListItem.highlight;
            highlightedItem.font = stateFont;
            highlightedItem.paddings = { 5, 7, 9, 11 };
            highlightedItem.icon.uvRect = { 70, 0, 16, 8 };
            highlightedItem.selectedMarkerColor = xx::RGBA8_Red;
            item->SetHighLight(true);
            check(item->RefText().color == xx::RGBA8_Red
                && item->RefText().bmf == stateFont
                && item->RefText().chars[0].uvRect.x == 23
                && item->RefSelectionMarker().position == xx::XY{ 11, 9 }
                && item->RefSelectionMarker().frame.uvRect.x == 70
                && item->RefSelectionMarker().color == xx::RGBA8_Red
                && std::abs(item->RefSelectionMarker().fixedScale.x - 86.f / 16.f) < 0.001f,
                "dropdown item hover applies its complete font glyph icon layout and selected marker style");
            item->SetHighLight(false);
            check(item->RefText().color == xx::RGBA8_Blue
                && item->RefText().bmf == secondSkin->dropDownListItem.normal.font
                && item->RefText().chars[0].uvRect.x == 0
                && item->RefSelectionMarker().position == xx::XY{ 4, 3 }
                && item->RefSelectionMarker().frame.uvRect.x == 0
                && item->RefSelectionMarker().color == xx::RGBA8_Yellow,
                "dropdown item mouse leave restores all normal style fields without losing selection");
            dropdown->RefPopupDismissArea().onOutsideClicked();

            auto closeBrightness = [](float a, float b) { return std::abs(a - b) < 0.0001f; };
            auto childBrightnessIs = [&](xx::Node* control, float expected) {
                for (auto& child : control->children) {
                    if (child->IsBaseOf<xx::Scale9>()) {
                        auto& part = *static_cast<xx::Scale9*>(child.pointer);
                        if (!closeBrightness(part.s9.colorplus, expected)) return false;
                        if (part.s9.cacheValid) {
                            for (auto const& q : part.s9.cachedQuads) {
                                if (!closeBrightness(q.colorplus, expected)) return false;
                            }
                        }
                    }
                    else if (child->IsBaseOf<xx::Label>()) {
                        if (!closeBrightness(static_cast<xx::Label*>(child.pointer)->colorplus, expected)) return false;
                    }
                    else if (child->IsBaseOf<xx::Image>()) {
                        if (!closeBrightness(static_cast<xx::Image*>(child.pointer)->colorplus, expected)) return false;
                    }
                }
                return true;
            };
            {
                auto defaults = xx::MakeShared<xx::UIDefaults>();
                auto background = makeAppearance(1, xx::RGBA8_White);
                defaults->FillSettings<1.f, 3.5f, .5f>(makeFont(), xx::RGBA8_White, background, { 2, 4, 2, 4 },
                    background, background, background, icon, icon, icon, icon);
                auto box = configRoot->Make<xx::CheckBox>();
                auto range = configRoot->Make<xx::Slider>();
                box->SetSkin(defaults);
                range->SetSkin(defaults);
                box->enabled = false;
                box->selected = range->selected = true;
                box->Init(1, 0, 0, { 100, 20 }, false);
                range->Init(1, 0, 0, 20, 20, 100, 20, .5);
                check(childBrightnessIs(box.pointer, .5f) && childBrightnessIs(range.pointer, 3.5f),
                    "FillSettings default callbacks apply initial disabled and selected states to every part");
                defaults->FillSettings<1.f, 2.f, .5f>(makeFont(), xx::RGBA8_White, background, { 2, 4, 2, 4 },
                    background, background, background, icon, icon, icon, icon);
                box->enabled = true;
                box->FillTransRecursive();
                range->selected = false;
                range->FillTransRecursive();
                check(childBrightnessIs(box.pointer, 3.5f) && childBrightnessIs(range.pointer, 1.f),
                    "refilling defaults leaves existing checkbox and slider brightness callbacks unchanged");
                range->selected = true;
                range->SetDefaults(defaults->slider).Commit();
                box->SetDefaults(defaults->checkBox).Commit();
                check(childBrightnessIs(box.pointer, 2.f) && childBrightnessIs(range.pointer, 2.f),
                    "SetDefaults explicitly installs replacement callbacks even for an unchanged highlight");
                box->SwapRemove();
                range->SwapRemove();
            }
            auto checkControlStates = [&](auto* control, auto& states, xx::Scale9& background, std::string_view name) {
                states.normal.colorplus = 0.8f;
                states.highlight.colorplus = 1.25f;
                states.normal.background.borderFrame.uvRect = { 71, 0, 48, 48 };
                states.normal.background.borderColor = xx::RGBA8_Red;
                states.highlight.background.borderFrame.uvRect = { 72, 0, 48, 48 };
                states.highlight.background.borderColor = xx::RGBA8_Green;
                states.dark = states.normal;
                states.dark.colorplus = 0.3f;
                states.dark.background.frame.uvRect.x = 61;
                states.dark.background.borderFrame.uvRect.x = 73;
                states.dark.background.borderColor = xx::RGBA8_Blue;
                auto borderIs = [&](xx::S9Cfg const& cfg) {
                    return background.s9.borderFrame.uvRect.data == cfg.borderFrame.uvRect.data
                        && background.s9.borderColor == cfg.borderColor;
                };
                if constexpr (requires { states.dark.font; }) states.dark.font = stateFont;
                control->SetSkin(firstSkin);
                control->selected = control->focused = false;
                control->SetEnabledRecursive(true);
                control->FillTransRecursive();
                auto passes = childBrightnessIs(control, 0.8f) && borderIs(states.normal.background);
                control->selected = control->focused = true;
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, 1.25f) && borderIs(states.highlight.background);
                control->SetEnabledRecursive(false);
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, 0.3f)
                    && background.s9.frame.uvRect.x == 61 && borderIs(states.dark.background);
                if constexpr (requires { states.dark.font; }) {
                    for (auto& child : control->children) {
                        if (child->template IsBaseOf<xx::Label>())
                            passes = passes && static_cast<xx::Label*>(child.pointer)->bmf == stateFont;
                    }
                }
                control->SetEnabledRecursive(true);
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, 1.25f) && borderIs(states.highlight.background);
                control->selected = control->focused = false;
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, 0.8f) && borderIs(states.normal.background);
                states.normal.background.borderFrame.Clear();
                states.normal.background.borderColor = xx::RGBA8_White;
                control->FillTransRecursive();
                check(passes && !background.s9.borderFrame && !background.s9.borderCacheValid
                    && borderIs(states.normal.background),
                    std::format("{} applies each state brightness and border and clears removed borders; disabled overrides selected and focused", name));
            };
            checkControlStates(labelButton.pointer, firstSkin->labelButton, labelButton->RefBackground(), "LabelButton");
            checkControlStates(imageButton.pointer, firstSkin->imageButton, imageButton->RefBackground(), "ImageButton");
            checkControlStates(imageLabelButton.pointer, firstSkin->imageLabelButton, imageLabelButton->RefBackground(), "ImageLabelButton");
            checkControlStates(dropdown.pointer, firstSkin->dropDownList, dropdown->RefBackground(), "DropDownList");

            auto checkCopiedStates = [&](auto* control, auto defaults, std::string_view name) {
                defaults.onStateChanged = [](auto& c, xx::UIState state) {
                    bool disabled = state == xx::UIState::Disabled;
                    bool highlighted = state == xx::UIState::Highlight;
                    c.SetColorplus(disabled ? .3f : highlighted ? 1.25f : .8f);
                    auto& background = c.RefBackground().s9;
                    if (disabled) background.borderFrame.uvRect = { 73, 0, 48, 48 };
                    else if (highlighted) background.borderFrame.uvRect = { 72, 0, 48, 48 };
                    else background.borderFrame.Clear();
                    ++c.RefBackground().z;  // Detect callbacks repeated for the same effective state.
                };
                auto& bg = control->RefBackground();
                control->SetDefaults(defaults);
                auto z = bg.z;
                control->Commit();
                defaults.onStateChanged = nullptr;
                control->Commit();
                auto passes = childBrightnessIs(control, .8f) && bg.z == z + 1;
                control->hovered = true;
                control->FillTransRecursive();
                control->selected = control->focused = true;
                control->hovered = false;
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, 1.25f) && bg.z == z + 2
                    && bg.s9.borderFrame.uvRect.x == 72;
                control->SetEnabledRecursive(false);
                control->FillTransRecursive();
                control->focused = false;
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, .3f) && bg.z == z + 3
                    && bg.s9.borderFrame.uvRect.x == 73;
                control->SetEnabledRecursive(true);
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, 1.25f) && bg.z == z + 4;
                control->selected = false;
                control->FillTransRecursive();
                check(passes && childBrightnessIs(control, .8f) && bg.z == z + 5
                    && !bg.s9.borderFrame && !bg.s9.borderCacheValid,
                    std::format("{} applies a copied callback once per effective state, including disable and restore", name));
            };
            checkCopiedStates(checkbox.pointer, firstSkin->checkBox, "CheckBox");
            checkCopiedStates(styledSlider.pointer, firstSkin->slider, "Slider");
            styledSlider->SetEnabledRecursive(false);
            styledSlider->FillTransRecursive();
            styledSlider->SetValue(.4).FillTransRecursive();
            check(childBrightnessIs(styledSlider.pointer, .3f)
                && styledSlider->RefFill().size.x == 40 && styledSlider->RefCaption().bmf == firstSkin->slider.font,
                "updating a disabled slider value preserves its font and disabled brightness");
            styledSlider->SetEnabledRecursive(true);
            styledSlider->FillTransRecursive();

            auto& itemStates = firstSkin->dropDownListItem;
            itemStates.normal.colorplus = 0.7f;
            itemStates.highlight.colorplus = 1.4f;
            itemStates.dark = itemStates.normal;
            itemStates.dark.colorplus = 0.2f;
            itemStates.dark.font = stateFont;
            itemStates.dark.textColor = xx::RGBA8_Red;
            firstSkin->dropDownList.dark.popup.color = xx::RGBA8_Blue;
            dropdown->PopList();
            auto stateItem = dropdown->ItemsAt(0);
            auto popupBrightness = closeBrightness(dropdown->RefPopupBackground().s9.colorplus, 0.8f)
                && childBrightnessIs(stateItem, 0.7f);
            stateItem->SetHighLight(true);
            popupBrightness = popupBrightness && childBrightnessIs(stateItem, 1.4f);
            dropdown->selected = dropdown->focused = true;
            dropdown->SetEnabledRecursive(false);
            dropdown->FillTransRecursive();
            popupBrightness = popupBrightness && childBrightnessIs(stateItem, 0.2f)
                && stateItem->RefText().bmf == stateFont
                && stateItem->RefText().color == xx::RGBA8_Red
                && dropdown->RefPopupBackground().s9.color == xx::RGBA8_Blue
                && closeBrightness(dropdown->RefPopupBackground().s9.colorplus, 0.3f);
            dropdown->SetEnabledRecursive(true);
            dropdown->FillTransRecursive();
            check(popupBrightness && childBrightnessIs(stateItem, 1.4f)
                && closeBrightness(dropdown->RefPopupBackground().s9.colorplus, 1.25f),
                "open dropdown popup and highlighted item switch to dark and restore after re-enabling");
            dropdown->RefPopupDismissArea().onOutsideClicked();
            dropdown->SetEnabledRecursive(false);
            dropdown->FillTransRecursive();
            dropdown->PopList();
            check(dropdown->RefPopupBackground().s9.color == xx::RGBA8_Blue
                && closeBrightness(dropdown->RefPopupBackground().s9.colorplus, 0.3f),
                "a popup created while disabled starts with the dark appearance and brightness");
            dropdown->RefPopupDismissArea().onOutsideClicked();
            dropdown->SetEnabledRecursive(true);
            dropdown->FillTransRecursive();

            labelButton->RefText().SetEnabledRecursive(false);
            labelButton->RefBackground().SetEnabledRecursive(false);
            labelButton->RefBackground().FillTrans();
            auto ownerBrightness = childBrightnessIs(labelButton.pointer, firstSkin->labelButton.normal.colorplus);
            labelButton->selected = true;
            labelButton->FillTransRecursive();
            ownerBrightness = ownerBrightness
                && childBrightnessIs(labelButton.pointer, firstSkin->labelButton.highlight.colorplus);
            labelButton->SetEnabledRecursive(false);
            labelButton->FillTransRecursive();
            ownerBrightness = ownerBrightness
                && childBrightnessIs(labelButton.pointer, firstSkin->labelButton.dark.colorplus);
            labelButton->selected = false;
            labelButton->SetEnabledRecursive(true);
            labelButton->FillTransRecursive();
            check(ownerBrightness
                && childBrightnessIs(labelButton.pointer, firstSkin->labelButton.normal.colorplus),
                "drawing children use their control's current skin brightness regardless of their own enabled state");

            xx::List<xx::ZNode> refreshedControlNodes;
            imageButton->enabled = false;
            imageButton->FillTransRecursive();
            xx::FillZNodes(refreshedControlNodes, imageButton.pointer);
            auto explicitStateApplied = !refreshedControlNodes.Empty()
                && imageButton->RefBackground().s9.frame.uvRect.x == firstSkin->imageButton.dark.background.frame.uvRect.x
                && closeBrightness(imageButton->RefBackground().s9.colorplus, firstSkin->imageButton.dark.colorplus);
            for (int pass = 0; pass < 2; ++pass) {
                refreshedControlNodes.Clear();
                imageButton->FillTransRecursive();
                xx::FillZNodes(refreshedControlNodes, imageButton.pointer);
                explicitStateApplied = explicitStateApplied
                    && childBrightnessIs(imageButton.pointer, firstSkin->imageButton.dark.colorplus);
            }
            refreshedControlNodes.Clear();
            imageButton->enabled = true;
            imageButton->FillTransRecursive();
            xx::FillZNodes(refreshedControlNodes, imageButton.pointer);
            check(explicitStateApplied && !refreshedControlNodes.Empty()
                && imageButton->RefBackground().s9.frame.uvRect.x == firstSkin->imageButton.normal.background.frame.uvRect.x
                && closeBrightness(imageButton->RefBackground().s9.colorplus, firstSkin->imageButton.normal.colorplus),
                "FillTransRecursive applies enabled changes before collecting drawing nodes");

            {
                auto drawingSkin = makeConfigSkin(1, xx::RGBA8_White);
                auto texture = xx::MakeShared<xx::GLTexture>();
                auto drawingAppearance = makeAppearance(1, xx::RGBA8_White);
                drawingAppearance.frame.tex = texture;
                auto font = makeFont();
                font->charArray['A'].texId = texture.pointer;
                drawingSkin->font = font;
                auto drawingLabel = configRoot->Make<xx::Label>();
                drawingLabel->SetSkin(drawingSkin);
                drawingLabel->Init(1, 0, 0, 20, xx::RGBA8_White, 0.6f).SetText("A");
                auto drawingImage = configRoot->Make<xx::Image>();
                drawingImage->SetSkin(drawingSkin);
                xx::Frame drawingFrame{ texture, 0, 0, 16, 16 };
                drawingImage->Init(1, 0, 0, drawingFrame, 0, true, xx::ImageRadians::Zero, xx::RGBA8_White, 0.8f);
                auto drawingScale9 = configRoot->Make<xx::Scale9>();
                drawingScale9->SetSkin(drawingSkin);
                drawingScale9->Init(1, 0, 0, { 100, 80 }, drawingAppearance.frame, drawingAppearance.center,
                    drawingAppearance.textureScale, drawingAppearance.color, 1.2f);
                // Capture submitted quads without opening a window or committing a GPU batch.
                auto previousShader = game.shader;
                auto& quad = game.shaderQuad;
                auto previousCount = quad.count;
                auto previousTexture = quad.lastTexture;
                game.shader = &quad;
                auto drawBrightnessIs = [&](xx::Node* node, float expected) {
                    quad.count = 0;
                    quad.lastTexture = nullptr;
                    node->Draw();
                    if (quad.count != (node->IsBaseOf<xx::Scale9>() ? 9 : 1)) return false;
                    for (int i = 0; i < quad.count; ++i) {
                        if (!closeBrightness(quad.data[i].colorplus, expected)) return false;
                    }
                    return true;
                };
                check(drawBrightnessIs(drawingLabel.pointer, 0.6f)
                    && drawBrightnessIs(drawingImage.pointer, 0.8f)
                    && drawBrightnessIs(drawingScale9.pointer, 1.2f),
                    "drawing nodes render the brightness explicitly assigned by the caller");

                drawingLabel->SetEnabledRecursive(false);
                drawingImage->SetEnabledRecursive(false);
                drawingScale9->SetEnabledRecursive(false);
                drawingLabel->SetSkin(drawingSkin);
                drawingImage->SetSkin(drawingSkin);
                drawingScale9->SetSkin(drawingSkin);
                check(drawBrightnessIs(drawingLabel.pointer, 0.6f)
                    && drawBrightnessIs(drawingImage.pointer, 0.8f)
                    && drawBrightnessIs(drawingScale9.pointer, 1.2f),
                    "SetSkin and enabled flags preserve caller-assigned drawing brightness");

                drawingLabel->colorplus = 0.17f;
                drawingImage->colorplus = 0.29f;
                drawingScale9->s9.colorplus = 0.43f;
                drawingScale9->FillTrans();
                check(drawBrightnessIs(drawingLabel.pointer, 0.17f)
                    && drawBrightnessIs(drawingImage.pointer, 0.29f)
                    && drawBrightnessIs(drawingScale9.pointer, 0.43f),
                    "explicitly assigning brightness members updates submitted drawing quads");

                drawingScale9->Init(1, 0, 0, { 100, 80 }, drawingAppearance.frame, drawingAppearance.center,
                    drawingAppearance.textureScale, drawingAppearance.color);
                check(drawingScale9->s9.colorplus == 1.f && drawBrightnessIs(drawingScale9.pointer, 1.f),
                    "repeated Scale9 Init without colorplus restores default brightness");

                auto cacheRoot = configRoot->Make<xx::Node>();
                cacheRoot->Init(1, { 5, 6 }, 0, { 2, 3 });
                auto cachedPanel = cacheRoot->Make<xx::Scale9>();
                cachedPanel->Init(1, { 7, 8 }, 0, { 120, 130 }, drawingAppearance.frame,
                    drawingAppearance.center, 1, xx::RGBA8_White);
                auto submittedPanelIs = [&](xx::XY expectedPos, xx::XY expectedSize,
                    xx::XY expectedBorderScale, xx::RGBA8 expectedColor, float expectedColorplus = 1.f) {
                    if (!drawBrightnessIs(cachedPanel.pointer, expectedColorplus)) return false;
                    auto const& bottomLeft = quad.data[6];
                    auto const& topRight = quad.data[2];
                    auto outputMax = topRight.pos + xx::XY{
                        topRight.texRect.w * topRight.scale.x, topRight.texRect.h * topRight.scale.y };
                    if (bottomLeft.pos != expectedPos || outputMax != expectedPos + expectedSize
                        || quad.data[0].scale != expectedBorderScale) return false;
                    for (int i = 0; i < quad.count; ++i) {
                        if (quad.data[i].color != expectedColor) return false;
                    }
                    return true;
                };
                cachedPanel->s9.color = xx::RGBA8_Blue;
                cachedPanel->alpha = 0.5f;
                cachedPanel->s9.texScale = { 4, 5 };
                auto explicitCacheRefresh = submittedPanelIs({ 19, 30 }, { 240, 390 }, { 2, 3 }, xx::RGBA8_White)
                    && cachedPanel->s9.color == xx::RGBA8_Blue
                    && cachedPanel->s9.texScale == xx::XY{ 4, 5 };
                cachedPanel->FillTrans();
                explicitCacheRefresh = explicitCacheRefresh
                    && submittedPanelIs({ 19, 30 }, { 240, 390 }, { 8, 15 }, { 0, 0, 255, 127 })
                    && cachedPanel->s9.color == xx::RGBA8_Blue
                    && cachedPanel->s9.texScale == xx::XY{ 4, 5 }
                    && cachedPanel->s9.pos == xx::XY{ 19, 30 }
                    && cachedPanel->s9.size == xx::XY{ 120, 130 }
                    && cachedPanel->s9.scale == xx::XY{ 2, 3 };
                cacheRoot->position = { 10, 20 };
                cacheRoot->scale = { 3, 4 };
                cacheRoot->FillTransRecursive();
                check(explicitCacheRefresh
                    && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 12, 20 }, { 0, 0, 255, 127 })
                    && cachedPanel->s9.pos == xx::XY{ 31, 52 }
                    && cachedPanel->s9.size == xx::XY{ 120, 130 }
                    && cachedPanel->s9.scale == xx::XY{ 3, 4 }
                    && cachedPanel->s9.texScale == xx::XY{ 4, 5 }
                    && cachedPanel->s9.color == xx::RGBA8_Blue,
                    "Scale9 caches change through FillTrans and inherit parent changes through FillTransRecursive");

                auto stableDrawingInputs = true;
                for (int pass = 0; pass < 3; ++pass) {
                    cachedPanel->FillTrans();
                    stableDrawingInputs = stableDrawingInputs
                        && cachedPanel->s9.color == xx::RGBA8_Blue
                        && cachedPanel->s9.texScale == xx::XY{ 4, 5 }
                        && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 12, 20 }, { 0, 0, 255, 127 });
                }
                check(stableDrawingInputs,
                    "repeated Scale9 refreshes preserve local appearance and apply scale and alpha exactly once");

                auto changedFrame = drawingAppearance.frame;
                changedFrame.uvRect.x = 13;
                changedFrame.uvRect.y = 17;
                cachedPanel->Set(changedFrame, { 1, 2, 6, 5 }, { 2, 3 }, { 10, 20, 30, 160 }, 0.65f);
                auto changedAppearanceCopied = cachedPanel->s9.frame.uvRect.x == 13
                    && cachedPanel->s9.frame.uvRect.y == 17
                    && cachedPanel->s9.center.x == 1 && cachedPanel->s9.center.y == 2
                    && cachedPanel->s9.center.w == 6 && cachedPanel->s9.center.h == 5
                    && cachedPanel->s9.color == xx::RGBA8{ 10, 20, 30, 160 }
                    && cachedPanel->s9.texScale == xx::XY{ 2, 3 }
                    && closeBrightness(cachedPanel->s9.colorplus, 0.65f);
                check(changedAppearanceCopied
                    && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 12, 20 }, { 0, 0, 255, 127 })
                    && quad.data[4].texRect.x == 2 && quad.data[4].texRect.y == 2
                    && quad.data[4].texRect.w == 2 && quad.data[4].texRect.h == 2,
                    "Set changes local inputs while preserving submitted drawing data until FillTrans");
                cachedPanel->FillTrans();
                auto changedAppearanceApplied = changedAppearanceCopied
                    && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 6, 12 }, { 10, 20, 30, 80 }, 0.65f)
                    && quad.data[4].texRect.x == 14 && quad.data[4].texRect.y == 19
                    && quad.data[4].texRect.w == 6 && quad.data[4].texRect.h == 5;
                for (int pass = 0; pass < 3; ++pass) {
                    cachedPanel->FillTrans();
                    changedAppearanceApplied = changedAppearanceApplied
                        && cachedPanel->s9.color == xx::RGBA8{ 10, 20, 30, 160 }
                        && cachedPanel->s9.texScale == xx::XY{ 2, 3 }
                        && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 6, 12 }, { 10, 20, 30, 80 }, 0.65f);
                }
                cachedPanel->alpha = 1.f;
                cachedPanel->FillTrans();
                check(changedAppearanceApplied
                    && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 6, 12 }, { 10, 20, 30, 160 }, 0.65f),
                    "FillTrans applies Set inputs and preserves source alpha across refreshes and opacity restoration");

                cachedPanel->Set(changedFrame, { 1, 2, 6, 5 }, { 2, 3 }, { 10, 20, 30, 160 });
                auto defaultBrightnessCopied = cachedPanel->s9.colorplus == 1.f
                    && drawBrightnessIs(cachedPanel.pointer, 0.65f);
                cachedPanel->FillTrans();
                check(defaultBrightnessCopied && drawBrightnessIs(cachedPanel.pointer, 1.f),
                    "Set without colorplus restores default brightness when FillTrans applies the inputs");

                {
                    auto sameQuad = [](xx::Shader_QuadData const& actual, xx::Shader_QuadData const& expected) {
                        return actual.pos == expected.pos && actual.anchor == expected.anchor
                            && actual.scale == expected.scale && actual.radians == expected.radians
                            && actual.colorplus == expected.colorplus && actual.color == expected.color
                            && actual.texRect.data == expected.texRect.data;
                    };
                    auto captureNode = [&](xx::Node* node) {
                        quad.count = 0;
                        quad.lastTexture = nullptr;
                        node->Draw();
                    };
                    auto backgroundMatchesS9 = [&](xx::Node* node, xx::S9Cfg const& appearance,
                        float brightness, int expectedCount) {
                        xx::S9 reference;
                        reference.frame = appearance.frame;
                        reference.center = appearance.center;
                        reference.texScale = appearance.textureScale;
                        reference.color = appearance.color;
                        reference.colorplus = brightness;
                        reference.pos = node->worldMinXY;
                        reference.size = node->size;
                        reference.scale = node->worldScale;
                        reference.anchor = 0;
                        reference.Update();
                        captureNode(node);
                        if (!reference.cacheValid || quad.count != expectedCount) return false;
                        for (int i = 0; i < 9; ++i) {
                            auto expected = reference.cachedQuads[i];
                            expected.color.a = (uint8_t)(appearance.color.a * node->alpha);
                            if (!sameQuad(quad.data[i], expected)) return false;
                        }
                        return true;
                    };
                    auto backgroundMatchesS9B = [&](xx::Node* node, xx::S9Cfg const& appearance,
                        float brightness, int expectedCount) {
                        if (!appearance.borderFrame) return backgroundMatchesS9(node, appearance, brightness, expectedCount);
                        xx::S9B reference;
                        reference.frame = appearance.frame;
                        reference.center = appearance.center;
                        reference.texScale = appearance.textureScale;
                        reference.color = appearance.color;
                        reference.borderFrame = appearance.borderFrame;
                        reference.borderColor = appearance.borderColor;
                        reference.colorplus = brightness;
                        reference.pos = node->worldMinXY;
                        reference.size = node->size;
                        reference.scale = node->worldScale;
                        reference.anchor = 0;
                        reference.Update();
                        captureNode(node);
                        if (!reference.borderCacheValid || quad.count != expectedCount) return false;
                        for (int i = 0; i < 9; ++i) {
                            auto border = reference.cachedBorderQuads[i];
                            auto body = reference.cachedQuads[i];
                            border.color.a = (uint8_t)(appearance.borderColor.a * node->alpha);
                            body.color.a = (uint8_t)(appearance.color.a * node->alpha);
                            if (!sameQuad(quad.data[i], border) || !sameQuad(quad.data[i + 9], body)) return false;
                        }
                        return true;
                    };

                    auto appearance = drawingAppearance;
                    appearance.color = { 11, 22, 33, 160 };
                    auto borderedPanel = cacheRoot->Make<xx::Scale9>();
                    borderedPanel->SetSkin(drawingSkin);
                    borderedPanel->Init(1, { 10, 20 }, 0, { 100, 80 }, appearance.frame,
                        appearance.center, appearance.textureScale, appearance.color, .7f);
                    borderedPanel->alpha = .5f;
                    borderedPanel->FillTrans();
                    check(!borderedPanel->s9.borderFrame && !borderedPanel->s9.borderCacheValid
                        && backgroundMatchesS9(borderedPanel.pointer, appearance, .7f, 9),
                        "Scale9 defaults to an empty border and submits the original S9 geometry colors and quad count");

                    xx::Frame borderFrame{ texture, 32, 40, 48, 48 };
                    constexpr xx::RGBA8 borderColor{ 210, 120, 80, 100 };
                    borderedPanel->s9.borderFrame = borderFrame;
                    borderedPanel->s9.borderColor = borderColor;
                    auto layerAlphaIs = [&](float opacity) {
                        borderedPanel->alpha = opacity;
                        for (int pass = 0; pass < 3; ++pass) {
                            borderedPanel->FillTrans();
                            captureNode(borderedPanel.pointer);
                            if (!borderedPanel->s9.borderCacheValid || quad.count != 18
                                || borderedPanel->s9.color != appearance.color
                                || borderedPanel->s9.borderColor != borderColor) return false;
                            for (int i = 0; i < 9; ++i) {
                                auto expectedBorder = borderColor;
                                expectedBorder.a = (uint8_t)(borderColor.a * opacity);
                                auto expectedBody = appearance.color;
                                expectedBody.a = (uint8_t)(appearance.color.a * opacity);
                                if (quad.data[i].color != expectedBorder || quad.data[i + 9].color != expectedBody
                                    || !sameQuad(quad.data[i], borderedPanel->s9.cachedBorderQuads[i])
                                    || !sameQuad(quad.data[i + 9], borderedPanel->s9.cachedQuads[i])) return false;
                            }
                        }
                        return true;
                    };
                    check(layerAlphaIs(.5f) && layerAlphaIs(0.f) && layerAlphaIs(1.f) && layerAlphaIs(.25f),
                        "Scale9 independently applies body and border alpha once across repeated refreshes transparency and restoration");

                    borderedPanel->s9.borderFrame.Clear();
                    borderedPanel->FillTrans();
                    auto borderRemoved = !borderedPanel->s9.borderCacheValid
                        && backgroundMatchesS9(borderedPanel.pointer, appearance, .7f, 9);
                    borderedPanel->s9.borderFrame = borderFrame;
                    check(borderRemoved && layerAlphaIs(.5f),
                        "clearing and restoring a Scale9 border preserves its body and restores both layer opacities");

                    auto borderAppearance = appearance;
                    borderAppearance.borderFrame = borderFrame;
                    borderAppearance.borderColor = borderColor;
                    borderedPanel->Init(1, { 10, 20 }, 0, { 100, 80 }, borderAppearance, .7f);
                    auto configApplied = layerAlphaIs(.5f);
                    borderedPanel->Set(appearance, .7f).FillTrans();
                    check(configApplied && !borderedPanel->s9.borderFrame && !borderedPanel->s9.borderCacheValid
                        && backgroundMatchesS9(borderedPanel.pointer, appearance, .7f, 9),
                        "Scale9 configuration Init copies both layers and configuration Set clears an omitted border");

                    for (auto* cfg : { &drawingSkin->textInput.normal, &drawingSkin->textInput.highlight,
                        &drawingSkin->textInput.dark }) {
                        cfg->background = appearance;
                        cfg->font = font;
                        cfg->colorplus = .7f;
                    }
                    auto drawingInput = cacheRoot->Make<xx::TextInput>();
                    drawingInput->SetSkin(drawingSkin);
                    drawingInput->Init(1, { 10, 20 }, 0, { 240, 48 }, 20);
                    auto inputUnchanged = true;
                    for (float opacity : { .5f, 0.f, 1.f }) {
                        drawingInput->alpha = opacity;
                        for (int pass = 0; pass < 3; ++pass) {
                            drawingInput->FillTrans();
                            inputUnchanged = inputUnchanged
                                && backgroundMatchesS9(drawingInput.pointer, appearance, .7f, 9);
                        }
                    }
                    check(inputUnchanged,
                        "TextInput with a default empty border retains the original S9 background and opacity across refreshes");

                    auto previousPickerFrames = game.uiColorPickerFrames;
                    game.uiColorPickerFrames = { drawingFrame, drawingFrame, drawingFrame, drawingFrame };
                    for (auto* cfg : { &drawingSkin->colorPicker.normal, &drawingSkin->colorPicker.highlight,
                        &drawingSkin->colorPicker.dark }) {
                        cfg->background = appearance;
                        cfg->font = font;
                        cfg->colorplus = 1.f;
                    }
                    auto drawingPicker = cacheRoot->Make<xx::ColorPicker>();
                    drawingPicker->SetSkin(drawingSkin);
                    drawingPicker->previewWidth = 0;
                    drawingPicker->showHexText = false;
                    drawingPicker->borderThickness = 0;
                    drawingPicker->Init(1, { 10, 20 }, 0, { 240, 160 }, xx::RGBA8_White, false);
                    auto pickerUnchanged = true;
                    for (float opacity : { .5f, 0.f, 1.f }) {
                        drawingPicker->alpha = opacity;
                        for (int pass = 0; pass < 3; ++pass) {
                            drawingPicker->FillTrans();
                            // Nine background quads precede four ramps and ten marker quads.
                            pickerUnchanged = pickerUnchanged
                                && backgroundMatchesS9(drawingPicker.pointer, appearance, 1.f, 23);
                        }
                    }
                    check(pickerUnchanged,
                        "ColorPicker with a default empty border retains the original S9 background opacity and draw order");
                    auto setBorderStates = [&](auto& states) {
                        states.normal.background = borderAppearance;
                        states.highlight.background = borderAppearance;
                        states.highlight.background.borderFrame.uvRect.x += 8;
                        states.highlight.background.borderColor = { 50, 150, 200, 120 };
                        states.dark.background = appearance;
                    };
                    setBorderStates(drawingSkin->textInput);
                    setBorderStates(drawingSkin->colorPicker);
                    auto checkEmbeddedBorder = [&](auto* control, auto& states, int contentQuads, std::string_view name) {
                        auto passed = true;
                        for (int state : { 0, 1, 2, 0 }) {
                            control->selected = state != 0;
                            control->enabled = state != 2;
                            auto const& cfg = states.Get(control);
                            for (float opacity : { .5f, 0.f, 1.f }) {
                                control->alpha = opacity;
                                for (int pass = 0; pass < 3; ++pass) {
                                    control->FillTrans();
                                    passed = passed && backgroundMatchesS9B(control, cfg.background, cfg.colorplus,
                                        (cfg.background.borderFrame ? 18 : 9) + contentQuads);
                                }
                            }
                        }
                        check(passed, std::format("{} skin borders preserve layer order geometry and opacity across state changes and repeated refreshes", name));
                    };
                    checkEmbeddedBorder(drawingInput.pointer, drawingSkin->textInput, 0, "TextInput");
                    checkEmbeddedBorder(drawingPicker.pointer, drawingSkin->colorPicker, 14, "ColorPicker");
                    auto plainSkin = xx::MakeShared<xx::Skin>(*drawingSkin);
                    plainSkin->textInput.normal.background = appearance;
                    plainSkin->colorPicker.normal.background = appearance;
                    drawingInput->SetSkin(plainSkin);
                    drawingPicker->SetSkin(plainSkin);
                    drawingInput->FillTrans();
                    drawingPicker->FillTrans();
                    check(backgroundMatchesS9(drawingInput.pointer, appearance, .7f, 9)
                        && backgroundMatchesS9(drawingPicker.pointer, appearance, 1.f, 23),
                        "assigning a borderless skin removes embedded TextInput and ColorPicker borders without leaving cached border quads");
                    game.uiColorPickerFrames = std::move(previousPickerFrames);
                }

                auto brightnessLayoutTarget = configRoot->Make<xx::Node>();
                brightnessLayoutTarget->SetSkin(drawingSkin);
                xx::Layouter brightnessLayout;
                brightnessLayout.SetFont(font).InitBegin(brightnessLayoutTarget, 1, 0, 0, 200)
                    .Text("A", 20).Image(drawingFrame, { 16, 16 }).InitEnd();
                auto& layoutLabel = brightnessLayoutTarget->At<xx::Label>(0);
                auto& layoutImage = brightnessLayoutTarget->At<xx::Image>(1);
                auto layoutBrightness = layoutLabel.skin == game.defaultSkin
                    && layoutImage.skin == game.defaultSkin
                    && drawBrightnessIs(&layoutLabel, 1.f)
                    && drawBrightnessIs(&layoutImage, 1.f);
                brightnessLayoutTarget->SetEnabledRecursive(false);
                layoutBrightness = layoutBrightness && drawBrightnessIs(&layoutLabel, 1.f)
                    && drawBrightnessIs(&layoutImage, 1.f);
                auto darkLayoutTarget = configRoot->Make<xx::Node>();
                darkLayoutTarget->SetSkin(drawingSkin);
                darkLayoutTarget->enabled = false;
                xx::Layouter darkLayout;
                darkLayout.SetFont(font).InitBegin(darkLayoutTarget, 1, 0, 0, 200)
                    .Text("A", 20).Image(drawingFrame, { 16, 16 }).InitEnd();
                check(layoutBrightness
                    && darkLayoutTarget->At<xx::Label>(0).skin == game.defaultSkin
                    && darkLayoutTarget->At<xx::Image>(1).skin == game.defaultSkin
                    && drawBrightnessIs(&darkLayoutTarget->At<xx::Label>(0), 1.f)
                    && drawBrightnessIs(&darkLayoutTarget->At<xx::Image>(1), 1.f),
                    "Layouter drawing children keep their own skin and default brightness regardless of target skin or enabled state");
                quad.count = previousCount;
                quad.lastTexture = previousTexture;
                game.shader = previousShader;
            }
            game.uiAutoUpdates.Clear();
        }
        {
            auto previousSkin = game.defaultSkin;
            auto previousMousePos = game.mousePos;
            auto makeLinkFont = [](int16_t size) {
                auto font = xx::MakeShared<xx::BMFont>();
                font->charArray.fill({});
                font->fontSize = font->lineHeight = size;
                font->charArray['A'].width = 8;
                font->charArray['A'].height = 16;
                font->charArray['A'].xadvance = 10;
                return font;
            };
            auto ambientSkin = xx::MakeShared<xx::Skin>();
            ambientSkin->font = makeLinkFont(40);
            game.defaultSkin = ambientSkin;
            auto linkSkin = xx::MakeShared<xx::Skin>();
            linkSkin->font = makeLinkFont(20);
            auto& states = linkSkin->link;
            states.normal.textColor = xx::RGBA8_Blue;
            states.normal.colorplus = 0.75f;
            states.highlight = states.normal;
            states.highlight.textColor = xx::RGBA8_Yellow;
            states.highlight.colorplus = 1.25f;
            states.dark = states.normal;
            states.dark.textColor = { 80, 80, 80, 255 };
            states.dark.colorplus = 0.25f;
            auto linkRoot = xx::MakeShared<xx::Node>();
            linkRoot->InitRoot(1);
            auto link = linkRoot->Make<xx::Link>();
            link->SetSkin(linkSkin);
            link->Init(50, { -1200, -1000 }, 0, 20).SetTextFTR("AA");
            auto& label = link->RefText();
            auto appearanceIs = [&](xx::LinkSkin const& cfg) {
                return label.color == cfg.textColor && label.colorplus == cfg.colorplus;
            };
            check(link->children.len == 1 && link->children[0]->typeId == xx::Label::cTypeId
                && link->IsBaseOf<xx::Button>() && link->size == xx::XY{ 20, 20 }
                && label.position == xx::XY{} && label.anchor == xx::XY{} && appearanceIs(states.normal),
                "Link creates only a Label and its clickable bounds match the text");
            check(!states.normal.font && label.bmf == linkSkin->font && label.bmf != ambientSkin->font,
                "Link without a state font uses its explicit skin's default font");
            link->SetTextFTR("AAAA");
            check(link->size == xx::XY{ 40, 20 }
                && link->PosInArea(link->trans()({ 39, 12 })),
                "Link SetTextFTR expands both layout and clickable bounds for longer text");
            link->selected = true;
            link->FillTransRecursive();
            check(appearanceIs(states.highlight), "selected Link highlights its text color and brightness");
            link->selected = false;
            link->FillTransRecursive();
            game.uiHandler.Reset();
            for (auto& button : game.mouse) button.Release();
            game.mousePos = link->trans()(link->size * 0.5f);
            check(link->OnMouseMove() == 1 && link->focused && owns(link.pointer)
                && appearanceIs(states.highlight),
                "hover focuses Link and applies the highlighted text appearance");
            int clicks{};
            link->onClicked = [&] { ++clicks; };
            link->selected = true;
            link->enabled = false;
            link->FillTransRecursive();
            check(appearanceIs(states.dark) && link->OnMouseMove() == 0
                && link->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT) == 0 && clicks == 0,
                "disabled Link uses dark text despite selection and focus and rejects interaction");
            link->enabled = true;
            link->selected = false;
            link->FillTransRecursive();
            check(link->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT) == 1 && clicks == 1
                && !link->focused && !game.uiHandler && appearanceIs(states.normal),
                "enabled Link invokes its click callback and restores normal text after losing focus");
            {
                auto previousCursor = game.uiCursor;
                auto previousArrow = game.uiCursor_arrow;
                auto previousHand = game.uiCursor_hand;
                auto previousHandler = game.uiHandler;
                auto arrowTexture = xx::MakeShared<xx::GLTexture>();
                auto handTexture = xx::MakeShared<xx::GLTexture>();
                game.uiCursor_arrow = xx::Frame(arrowTexture, 0, 0, 1, 1);
                game.uiCursor_hand = xx::Frame(handTexture, 0, 0, 1, 1);
                link->selected = true;
                game.BaseUpdate();
                check(game.uiCursor.tex == arrowTexture,
                    "selected Link does not change the cursor without a pointer hover");
                link->selected = false;
                auto hoverPoint = link->trans()(link->size * 0.5f);
                game.HandleMouseMove(hoverPoint);
                game.BaseUpdate();
                check(game.uiCursor.tex == handTexture && link->focused,
                    "hovering Link registers its update and switches the cursor to the configured hand");
                game.BaseUpdate();
                check(game.uiCursor.tex == handTexture,
                    "a hovered Link reapplies the hand after each frame restores the arrow");
                game.HandleMouseMove({ -1100, -1000 });
                game.BaseUpdate();
                check(game.uiCursor.tex == arrowTexture && !link->focused,
                    "leaving Link restores the arrow cursor on the next update");
                game.HandleMouseMove(hoverPoint);
                game.BaseUpdate();
                game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
                game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
                game.BaseUpdate();
                check(clicks == 2 && !link->focused && game.uiCursor.tex == arrowTexture,
                    "clicking Link keeps Button's existing focus cleanup and unregisters its update");
                game.HandleMouseMove(hoverPoint);
                link->enabled = false;
                game.BaseUpdate();
                auto disabledArrow = game.uiCursor.tex == arrowTexture;
                link->enabled = true;
                link->visible = false;
                game.BaseUpdate();
                auto hiddenArrow = game.uiCursor.tex == arrowTexture;
                link->visible = true;
                linkRoot->enabled = false;
                game.BaseUpdate();
                auto disabledParentArrow = game.uiCursor.tex == arrowTexture;
                linkRoot->enabled = true;
                linkRoot->visible = false;
                game.BaseUpdate();
                check(disabledArrow && hiddenArrow && disabledParentArrow && game.uiCursor.tex == arrowTexture,
                    "disabled or hidden Link and unavailable ancestors leave the default arrow without moving the pointer");
                linkRoot->visible = true;
                game.BaseUpdate();
                check(game.uiCursor.tex == handTexture,
                    "restoring a hovered Link's availability reapplies the hand without moving the pointer");
                auto otherParent = linkRoot->Make<xx::Node>();
                otherParent->Init(0, 0, 0);
                auto other = otherParent->Make<xx::Link>();
                other->SetSkin(linkSkin);
                other->Init(50, { -1200, -1080 }, 0, 20).SetTextFTR("AA");
                game.HandleMouseMove(other->trans()(other->size * 0.5f));
                game.BaseUpdate();
                check(game.uiCursor.tex == handTexture && owns(other.pointer),
                    "moving between Links transfers the hand cursor to the new hover target");
                otherParent->SwapRemove();
                game.BaseUpdate();
                check(game.uiCursor.tex == arrowTexture && other->parent.TryGetPointer() == otherParent.pointer,
                    "detaching a hovered Link's ancestor restores arrow even while shared references retain the subtree");
                linkRoot->Add(otherParent);
                otherParent->FillTransRecursive();
                game.HandleMouseMove(other->trans()(other->size * 0.5f));
                other->SwapRemove();
                game.BaseUpdate();
                auto detachedArrow = game.uiCursor.tex == arrowTexture;
                other.Reset();
                game.BaseUpdate();
                check(detachedArrow && !game.uiHandler && game.uiCursor.tex == arrowTexture,
                    "detaching or destroying a hovered Link restores the arrow cursor");
                game.HandleMouseMove(hoverPoint);
                auto captured = linkRoot->Make<xx::Button>();
                captured->Init(60, { -1200, -1160 }, 0, { 40, 20 });
                captured->SetToUIHandler(true);
                game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
                game.BaseUpdate();
                check(game.uiCursor.tex == arrowTexture,
                    "another control's mouse capture prevents Link from taking the hand cursor");
                game.mouse[GLFW_MOUSE_BUTTON_LEFT].Release();
                captured->SetToUIHandler(false);
                game.HandleMouseMove(hoverPoint);
                game.BaseUpdate();
                check(game.uiCursor.tex == handTexture,
                    "Link resumes the hand cursor when hovering after another control releases capture");
                game.uiCursor_hand.Clear();
                game.BaseUpdate();
                auto missingHandArrow = game.uiCursor.tex == arrowTexture;
                auto customTexture = xx::MakeShared<xx::GLTexture>();
                game.uiCursor = xx::Frame(customTexture, 0, 0, 1, 1);
                game.uiCursor_arrow.Clear();
                game.BaseUpdate();
                check(missingHandArrow && !game.uiCursor.tex,
                    "missing hand falls back to arrow and missing cursor resources clear the frame override");
                game.uiCursor_hand = xx::Frame(handTexture, 0, 0, 1, 1);
                game.BaseUpdate();
                check(game.uiCursor.tex == handTexture,
                    "a hovered Link can apply the configured hand without a custom arrow resource");
                link->LostFocus();
                game.uiCursor_arrow = xx::Frame(arrowTexture, 0, 0, 1, 1);
                {
                    auto clippedParent = linkRoot->Make<xx::Node>();
                    clippedParent->Init(0, { -1200, -1240 }, 0, 1, { 80, 40 });
                    clippedParent->SetScissorRecursive(xx::WeakFromThis(clippedParent.pointer));
                    auto selfRemovingLink = clippedParent->Make<xx::Link>();
                    selfRemovingLink->SetSkin(linkSkin);
                    selfRemovingLink->Init(70, 0, 0, 20).SetTextFTR("AA");
                    auto weakLink = xx::WeakFromThis(selfRemovingLink.pointer);
                    bool aliveAfterRemoval{};
                    selfRemovingLink->onClicked = [&] {
                        weakLink->SwapRemove();
                        aliveAfterRemoval = !!weakLink;
                    };
                    auto selfRemovingPoint = selfRemovingLink->trans()(selfRemovingLink->size * 0.5f);
                    selfRemovingLink.Reset();
                    game.HandleMouseMove(selfRemovingPoint);
                    game.BaseUpdate();
                    auto hoveredHand = game.uiCursor.tex == handTexture;
                    game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
                    game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
                    game.BaseUpdate();
                    check(hoveredHand && aliveAfterRemoval && !weakLink && game.uiCursor.tex == arrowTexture,
                        "a clipped Link removed by its click callback survives through Update and leaves the default arrow");
                }
                game.uiCursor = std::move(previousCursor);
                game.uiCursor_arrow = std::move(previousArrow);
                game.uiCursor_hand = std::move(previousHand);
                game.uiHandler = std::move(previousHandler);
            }
            // Inspect only underline submissions: no window or GPU batch commit.
            auto previousRect = game.uiTextInputRect;
            auto& quad = game.shaderQuad;
            auto previousShader = game.shader;
            auto previousCount = quad.count;
            auto previousTexture = quad.lastTexture;
            auto texture = xx::MakeShared<xx::GLTexture>();
            game.uiTextInputRect = xx::Frame(texture, 80, 90, 2, 4);
            game.shader = &quad;
            auto captureUnderline = [&] {
                quad.count = 0;
                quad.lastTexture = nullptr;
                link->Draw();
                return std::vector<xx::Shader_QuadData>(quad.data.get(), quad.data.get() + quad.count);
            };
            states.highlight.underlineThickness = 1.5f;
            states.highlight.underlineOffset = 2.5f;
            states.highlight.textColor = { 20, 100, 240, 160 };
            check(captureUnderline().empty(), "normal Link leaves the text without an underline");

            linkSkin->font->charArray['A'].yoffset = 3;
            auto& secondGlyph = linkSkin->font->charArray['B'];
            secondGlyph.width = 9;
            secondGlyph.height = 10;
            secondGlyph.xadvance = 12;
            secondGlyph.yoffset = 7;
            link->selected = true;
            link->scale = { 2, 3 };
            label.scale = { 1.5f, 0.5f };
            link->SetAlphaRecursive(0.5f);
            link->SetTextFTR("AB");
            auto underline = captureUnderline();
            check(underline.size() == 1 && underline[0].texRect.data == game.uiTextInputRect.uvRect.data
                && underline[0].pos == label.worldMinXY + xx::XY{ 0, -16.5f }
                && underline[0].anchor == xx::XY{} && underline[0].scale == xx::XY{ 33, 0.5625f }
                && underline[0].color == xx::RGBA8{ 20, 100, 240, 80 }
                && underline[0].colorplus == 1.25f && link->size == xx::XY{ 33, 10 },
                "highlight underline follows the lowest glyph, offset, thickness, text scale and alpha exactly once");
            link->enabled = false;
            link->focused = true;
            link->FillTransRecursive();
            check(captureUnderline().empty(),
                "disabled Link suppresses the highlight underline despite selection and focus");
            link->enabled = true;
            link->focused = false;
            link->FillTransRecursive();
            states.highlight.underlineThickness = 0;
            check(captureUnderline().empty(), "highlight underline can be disabled by setting its thickness to zero");
            states.highlight.underlineThickness = 1.5f;
            link->SetTextFTR("AAAA");
            underline = captureUnderline();
            check(underline.size() == 1 && underline[0].scale.x == 60
                && underline[0].pos == label.worldMinXY + xx::XY{ 0, -10.5f },
                "Link text replacement refreshes underline width and glyph bottom");
            label.visible = false;
            check(captureUnderline().empty(), "hidden Link text does not leave an underline behind");
            label.visible = true;
            link->SetTextFTR("");
            check(link->size == xx::XY{} && captureUnderline().empty(),
                "clearing Link text clears both its clickable bounds and underline");
            link->SetTextFTR("A");
            game.uiTextInputRect.Clear();
            check(captureUnderline().empty(), "Link skips underline drawing when the solid frame is unavailable");
            link->selected = false;
            game.uiTextInputRect = std::move(previousRect);
            quad.count = previousCount;
            quad.lastTexture = previousTexture;
            game.shader = previousShader;
            game.uiAutoUpdates.Clear();
            game.mousePos = previousMousePos;
            game.defaultSkin = std::move(previousSkin);
        }
        dropdownlist2_smoke::Run(game, check);
        logview_smoke::Run(game, check);
        textinput_smoke::Run(game, check);
        window_smoke::Run(game, check);
        taskbar_smoke::Run(game, check);
        hover_cache_smoke::Run(game, check);
        layout_update_smoke::Run(game, check);
        game.defaultSkin = std::move(originalSkin);
        std::println(std::cout, "UI input smoke: {} checks, {} failures", checks, failures);
        return failures ? 1 : 0;
    }
}
