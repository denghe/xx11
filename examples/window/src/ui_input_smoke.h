#pragma once
#include "game.h"
#include "scene_ui.h"
#include "textinput_smoke.h"
#include "dropdownlist_smoke.h"
#include "logview_smoke.h"
#include "window_smoke.h"
#include "taskbar_smoke.h"
#include "hover_cache_smoke.h"
#include "layout_update_smoke.h"
#include "bmtext_smoke.h"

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

    struct DerivedCheckBox : LayoutProbe<xx::CheckBox> {
        static constexpr uint32_t cTypeId{ 0x00141111 };
    };

    struct FontButton : LayoutProbe<xx::LabelButton> {
        xx::Shared<xx::BMFont> normalFont, alternateFont;
        xx::Paddings normalPadding, alternatePadding;

        void ChangeFont(bool alternate) {
            SetPaddings(alternate ? alternatePadding : normalPadding);
            auto& text = RefText();
            text.txt.bmf = alternate ? alternateFont : normalFont;
            text.RebuildGlyphs();
        }
    };

    inline int Run(Game& game) {
        auto originalDefaults = std::move(game.uiDefaults);
        game.uiDefaults = {};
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
            struct InputProbe : xx::MouseEventHandlerNode {
                int moves{}, presses{};
                int32_t OnMouseMove() override { ++moves; return 1; }
                int32_t OnMouseDown(int32_t) override { ++presses; return 1; }
            };
            auto oldMin = game.worldMinXY, oldMax = game.worldMaxXY, oldMouse = game.mousePos;
            auto oldButtons = game.mouse;
            game.worldMinXY = { -400, -300 };
            game.worldMaxXY = { 400, 300 };
            auto layer = xx::MakeShared<xx::Node>();
            layer->InitRoot(1);
            auto probe = layer->Make<InputProbe>();
            probe->InitDerived<InputProbe>(10, 0, .5f, 1, { 1200, 900 });
            auto panel = layer->Make<xx::Node>();
            panel->Init(11, { 120, 40 }, 0, { 2, .5f }, { 80, 100 });
            panel->scissor = panel;
            auto content = panel->Make<xx::Node>();
            content->Init(13, 0, 0, 1, panel->size);
            auto mask = panel->Make<xx::Background>();
            int requests{};
            mask->Init(12, content).onOutsideClicked = [&] { ++requests; };
            auto coversWindow = [&] {
                return mask->worldMinXY == game.worldMinXY && mask->worldMaxXY == game.worldMaxXY;
            };
            auto click = [&](int button) {
                game.HandleMouseButtonPressed(button);
                game.HandleMouseButtonReleased(button);
            };
            check(coversWindow(), "Background covers the window under a scaled, translated, clipped parent");
            game.HandleMouseMove(game.worldMinXY + 5);
            click(GLFW_MOUSE_BUTTON_RIGHT);
            click(GLFW_MOUSE_BUTTON_MIDDLE);
            check(!probe->moves && !probe->presses && !requests,
                "Background swallows movement and non-left buttons outside the parent without dismissing");
            game.HandleMouseMove(content->trans()(content->size * .5f));
            click(GLFW_MOUSE_BUTTON_LEFT);
            check(!requests && !probe->presses, "Background swallows a left click inside content without dismissing");

            game.worldMinXY = { -480, -360 };
            game.worldMaxXY = { 480, 360 };
            game.UpdateUILayout();
            check(coversWindow(), "UpdateUILayout resizes Background to the new window bounds");
            game.HandleMouseMove(game.worldMaxXY - 5);
            click(GLFW_MOUSE_BUTTON_LEFT);
            check(requests == 1 && !probe->moves && !probe->presses,
                "Background handles an outside left click in the newly exposed window area");
            mask->HandleESC();
            check(requests == 2, "Background requests dismissal once on ESC");
            using Reason = xx::Background::DismissReason;
            std::vector<Reason> reasons;
            mask->onDismiss = [&](Reason reason) { reasons.push_back(reason); };
            click(GLFW_MOUSE_BUTTON_RIGHT);
            click(GLFW_MOUSE_BUTTON_LEFT);
            mask->HandleESC();
            mask->RequestDismiss();
            check(requests == 2 && reasons == std::vector{ Reason::OutsideClick, Reason::Escape, Reason::Programmatic },
                "Background distinguishes outside click, Escape and programmatic dismissal without duplicate callbacks");
            mask->onDismiss = {};
            mask->onOutsideClicked = {};
            click(GLFW_MOUSE_BUTTON_LEFT);
            mask->HandleESC();
            check(!probe->presses && requests == 2, "Background safely consumes clicks and ESC without a callback");

            xx::Weak<xx::Background> weakMask = mask;
            bool aliveInCallback{};
            mask->onOutsideClicked = [&] {
                mask->SwapRemove();
                mask.Reset();
                aliveInCallback = !!weakMask;
            };
            mask->HandleESC();
            check(aliveInCallback && !weakMask, "ESC keeps a self-removing Background alive until its callback returns");
            game.HandleMouseMove(game.worldMaxXY - 5);
            click(GLFW_MOUSE_BUTTON_RIGHT);
            check(probe->moves == 1 && probe->presses == 1, "removing Background restores underlying input");
            game.worldMinXY = oldMin;
            game.worldMaxXY = oldMax;
            game.mousePos = oldMouse;
            game.mouse = oldButtons;
            game.UpdateUILayout();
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

        check(low->IsBaseOf<xx::ButtonBase>() && low->IsBaseOf<xx::Button>(),
            "free-form buttons retain the shared button input type");
        low->SetFocus();
        check(low->focused && owns(low), "SetFocus captures input for the focused button");
        low->LostFocus();
        check(!low->focused && !game.uiHandler, "LostFocus clears focus and releases input");

        {
            game.uiDefaults.button.onStateChanged = [](xx::Button& b, xx::UIState s) {
                b.alpha = s == xx::UIState::Disabled ? .25f : s == xx::UIState::Highlight ? .75f : .5f;
            };
            auto added = root->Make<xx::Button>();
            added->Init(0, { -500, -500 }, 0, { 20, 20 });
            game.uiDefaults.button = {};
            check(added->alpha == .5f && !low->onStateChanged, "only new buttons copy changed defaults");
            added->SetFocus();
            check(added->alpha == .75f && low->alpha == 1.f, "a copied callback survives replacement");
            added->LostFocus();
            check(added->alpha == .5f, "button restores normal appearance on focus loss");
            auto custom = root->Make<LayoutProbe<xx::Button>>();
            custom->BeginInit(1, { -500, -500 }, 0, { 30, 30 });
            auto child = custom->Make<xx::Image>();
            custom->onStateChanged = [](xx::Button& b, xx::UIState s) {
                auto& icon = b.At<xx::Image>(0);
                ++icon.z;
                icon.visible = s == xx::UIState::Highlight;
            };
            custom->Commit();
            check(child->z == 1 && !child->visible, "Commit applies the initial state after assembling custom button parts");
            custom->selected = true;
            custom->FillTransRecursive();
            auto highlightedLayouts = custom->layoutCalls;
            custom->SetFocus();
            check(custom->focused && owns(custom) && custom->layoutCalls == highlightedLayouts,
                "selected button captures focus without laying out the highlighted subtree again");
            custom->LostFocus();
            check(!custom->focused && !game.uiHandler && custom->layoutCalls == highlightedLayouts,
                "selected button releases focus without repeating highlight layout");
            custom->hovered = true;
            custom->FillTransRecursive();
            check(child->z == 2 && child->visible, "hover on a selected button does not reapply highlight");
            custom->SetEnabledRecursive(false);
            custom->FillTransRecursive();
            check(child->z == 3 && !child->visible, "disabled takes priority over highlight");
            custom->SetEnabledRecursive(true);
            custom->selected = custom->hovered = false;
            custom->FillTransRecursive();
            auto normalLayouts = custom->layoutCalls;
            custom->SetFocus();
            check(custom->layoutCalls == normalLayouts + 1 && child->visible,
                "focus refreshes the custom button when its appearance changes to highlight");
            custom->LostFocus();
            check(custom->layoutCalls == normalLayouts + 2 && !child->visible,
                "focus loss refreshes the custom button when its appearance returns to normal");
            custom->SwapRemove();
            added->SwapRemove();
        }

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
        checkLayout.operator()<xx::CheckBox>("CheckBox");
        checkLayout.operator()<xx::DropDownList>("DropDownList");
        checkLayout.operator()<xx::Slider>("Slider");
        checkLayout.operator()<DerivedLabelButton>("derived LabelButton");
        checkLayout.operator()<xx::Button>("Button");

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
            auto font = xx::MakeShared<xx::BMFont>();
            font->charArray.fill({});
            font->fontSize = font->lineHeight = 32;
            xx::SliderDefaults cfg;
            cfg.font = font;
            cfg.paddings = { 20, 40, 20, 40 };
            for (auto* appearance : { &cfg.background, &cfg.bar, &cfg.block }) {
                appearance->frame.uvRect = { 0, 0, 16, 16 };
                appearance->textureScale = { 3, 3 };
                appearance->center = { 2, 2, 2, 2 };
                appearance->color = 0xFFFFFF_rgb;
            }
            cfg.onStateChanged = [](xx::Slider& s, xx::UIState state) {
                s.RefBackground().s9.color = state == xx::UIState::Disabled ? 0x0000FF_rgb
                    : state == xx::UIState::Highlight ? 0x00FF00_rgb : 0xFF0000_rgb;
            };
            auto hoverRoot = xx::MakeShared<xx::Node>();
            hoverRoot->InitRoot(1);
            auto previousUpdates = std::move(game.uiAutoUpdates);
            auto hoveredSlider = hoverRoot->Make<xx::Slider>();
            hoveredSlider->Init(20, { 600, 100 }, 0, 80, 20, 160, 20, 0.25, cfg);
            int changes{};
            hoveredSlider->onChanged = [&](double) { ++changes; };
            auto normal = [&] { return hoveredSlider->RefBackground().s9.color == 0xFF0000_rgb; };
            auto highlighted = [&] { return hoveredSlider->RefBackground().s9.color == 0x00FF00_rgb; };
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
                && hoveredSlider->RefBackground().s9.color == 0x0000FF_rgb,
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
                && hoveredSlider->RefBackground().s9.color == 0x0000FF_rgb,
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
            auto savedScrollDefaults = game.uiDefaults.scrollView;
            xx::ScrollViewDefaults testScrollbar;
            testScrollbar.scrollBarWidth = testScrollbar.scrollBarHeight = 12.f;
            testScrollbar.scrollBarHorizontalAlpha = testScrollbar.scrollBarVerticalAlpha = 1.f;
            for (auto* appearance : { &testScrollbar.scrollBarTrack, &testScrollbar.scrollBarThumb }) {
                appearance->frame.uvRect = { 0, 0, 16, 16 };
                appearance->textureScale = { 3, 3 };
                appearance->center = { 2, 2, 2, 2 };
                appearance->color = 0xFFFFFF_rgb;
            }
            testScrollbar.scrollBarColorplus = 0.35f;
            testScrollbar.onBarStateChanged = [](xx::ScrollBarBase& bar, xx::UIState state) {
                using enum xx::UIState;
                bar.SetColorplus(state == Highlight ? 1.f / .35f : state == Disabled ? .5f : 1.f);
            };
            game.uiDefaults.scrollView = testScrollbar;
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
                && view->barDefaults.scrollBarWidth == 12.f && view->barDefaults.scrollBarHeight == 12.f
                && view->barDefaults.scrollBarHorizontalAlpha == 1.f && view->barDefaults.scrollBarVerticalAlpha == 1.f,
                "scrollbar dimensions and opacity begin unset with defaults captured by the view");
            game.uiDefaults.scrollView.scrollBarWidth = 7.f;
            game.uiDefaults.scrollView.scrollBarTrack.color = 0x0000FF_rgb;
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
                "both scrollbars use the initial thickness and contain a track and a separate thumb");
            check(vertical->RefTrack().s9.color == 0xFFFFFF_rgb && horizontal->RefTrack().s9.color == 0xFFFFFF_rgb,
                "creating a scrollbar later still uses the view's initial colors");
            game.uiDefaults.scrollView = testScrollbar;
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
            auto translucent = testScrollbar;
            translucent.scrollBarTrack.color.a = 192;
            translucent.scrollBarThumb.color.a = 160;
            view->SetDefaults(translucent);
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
            view->SetDefaults(testScrollbar);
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
                auto bordered = testScrollbar;
                leaveBars();
                for (auto* appearance : { &bordered.background, &bordered.scrollBarTrack, &bordered.scrollBarThumb }) {
                    appearance->borderFrame.uvRect = { 41, 43, 48, 48 };
                    appearance->borderColor = WithAlpha(0x5078A0_rgb, 100);
                }
                bordered.onBarStateChanged = [](xx::ScrollBarBase& bar, xx::UIState state) {
                    bar.RefThumb().s9.borderColor = state == xx::UIState::Highlight
                        ? 0x00FF00_rgb : WithAlpha(0x5078A0_rgb, 100);
                };
                view->SetDefaults(bordered);
                auto borderApplied = view->RefBackground().s9.borderFrame.uvRect.x == 41
                    && view->RefBackground().s9.borderColor == WithAlpha(0x5078A0_rgb, 100);
                for (auto* bar : { horizontal.pointer, vertical.pointer }) {
                    borderApplied = borderApplied && bar->RefTrack().s9.borderFrame.uvRect.x == 41
                        && bar->RefThumb().s9.borderFrame.uvRect.x == 41
                        && bar->RefTrack().s9.borderColor == WithAlpha(0x5078A0_rgb, 100);
                }
                moveOnBar(*horizontal, horizontal->size * 0.5f);
                borderApplied = borderApplied && horizontal->RefThumb().s9.borderColor == 0x00FF00_rgb
                    && vertical->RefThumb().s9.borderColor == WithAlpha(0x5078A0_rgb, 100);
                view->SetDefaults(testScrollbar);
                leaveBars();
                view->FillTransRecursive();
                check(borderApplied && view->RefBackground().s9.borderFrame.uvRect.data == 0
                    && horizontal->RefTrack().s9.borderFrame.uvRect.data == 0
                    && horizontal->RefThumb().s9.borderFrame.uvRect.data == 0
                    && vertical->RefTrack().s9.borderFrame.uvRect.data == 0
                    && vertical->RefThumb().s9.borderFrame.uvRect.data == 0,
                "scroll view background tracks and thumbs apply borders and hover colors and clear removed borders");
            }
            {
                auto originalViewConfig = testScrollbar;
                auto originalBackground = testScrollbar.background.color;
                leaveBars();
                auto& background = view->RefBackground();
                auto originalTrack = horizontal->RefTrack().s9.color;
                testScrollbar.scrollBarTrack.color = 0xFF0000_rgb;
                testScrollbar.scrollBarHeight = 14.f;
                testScrollbar.background.color = 0x00FF00_rgb;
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
                check(almostEqual(horizontal->size.y, 12.f) && horizontal->RefTrack().s9.color == originalTrack
                    && background.s9.color == originalBackground,
                    "FillTrans only refreshes local data after the source configuration changes");
                view->SetDefaults(testScrollbar);
                view->Draw();
                auto explicitRefreshApplied = !view->scrollBarsDirty
                    && almostEqual(horizontal->size.y, 14.f)
                    && horizontal->RefTrack().s9.color == 0xFF0000_rgb
                    && background.s9.color == 0x00FF00_rgb;
                testScrollbar.background.color = 0x0000FF_rgb;
                view->scrollBarsDirty = true;
                view->Draw();
                check(view->scrollBarsDirty && background.s9.color == 0x00FF00_rgb,
                    "Draw leaves pending scrollbar layout and background state unchanged");
                game.UpdateUILayout();
                check(explicitRefreshApplied && !view->scrollBarsDirty
                    && almostEqual(horizontal->size.y, 14.f)
                    && horizontal->RefTrack().s9.color == 0xFF0000_rgb
                    && background.s9.color == 0x00FF00_rgb,
                    "SetDefaults refreshes background and bars while scrollbar layout alone preserves the background");

                testScrollbar.background.color = 0xFFFF00_rgb;
                view->SetHorizontalScrollBarAlpha(0.75f);
                auto backgroundUnchanged = !view->scrollBarsDirty && background.s9.color == 0x00FF00_rgb;
                auto oldPosition = view->children[0]->position;
                auto moved = view->UpdateContentPosition({ oldPosition.x == 0.f ? -1.f : 0.f, oldPosition.y });
                backgroundUnchanged = backgroundUnchanged && moved
                    && !view->scrollBarsDirty && background.s9.color == 0x00FF00_rgb;
                view->UpdateContentPosition(oldPosition);
                view->SetHorizontalScrollBarAlpha(1.f);
                view->SetDefaults(testScrollbar);
                view->Draw();
                check(backgroundUnchanged && !view->scrollBarsDirty
                    && background.s9.color == 0xFFFF00_rgb,
                    "scrollbar setters and content movement preserve the background until SetDefaults");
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
                testScrollbar = originalViewConfig;
                view->SetDefaults(testScrollbar);
                tick();
            }
            {
                auto sliderTrackColor = game.uiDefaults.slider.bar.color;
                auto sliderThumbColor = game.uiDefaults.slider.block.color;
                auto defaults = testScrollbar;
                auto clearOverrides = [&] {
                    view->scrollBarWidth = view->scrollBarHeight = -1.f;
                    view->scrollBarAlpha[0] = view->scrollBarAlpha[1] = -1.f;
                    view->scrollBarsDirty = true;
                    tick();
                };
                clearOverrides();
                defaults.scrollBarWidth = 22.f;
                defaults.scrollBarHeight = 16.f;
                defaults.scrollBarHorizontalAlpha = 0.55f;
                defaults.scrollBarVerticalAlpha = 0.65f;
                defaults.scrollBarTrack.color = WithAlpha(0x285078_rgb, 192);
                defaults.scrollBarThumb.color = WithAlpha(0xA0C8F0_rgb, 160);
                defaults.scrollBarColorplus = 0.2f;
                defaults.onBarStateChanged = [](xx::ScrollBarBase& bar, xx::UIState state) {
                    using enum xx::UIState;
                    bar.SetColorplus(state == Highlight ? 4.f : state == Disabled ? .4f : 1.f);
                };
                view->SetDefaults(defaults);
                leaveBars();
                check(almostEqual(horizontal->size.y, 16.f) && almostEqual(vertical->size.x, 22.f)
                    && alphaIs(*horizontal, 0.55f) && alphaIs(*vertical, 0.65f),
                    "existing scrollbars apply new dimensions and per-axis opacity through SetDefaults");
                check(horizontal->RefTrack().s9.color == defaults.scrollBarTrack.color
                    && vertical->RefThumb().s9.color == defaults.scrollBarThumb.color
                    && horizontal->RefTrack().s9.color.r == 40
                    && horizontal->RefTrack().s9.color.g == 80
                    && vertical->RefThumb().s9.color.b == 240,
                    "scrollbars render independent track and thumb colors including alpha");
                check(brightnessIs(*horizontal, 0.2f) && brightnessIs(*vertical, 0.2f),
                    "idle scrollbar brightness comes from the local configuration");
                moveOnBar(*horizontal, horizontal->size * 0.5f);
                check(horizontal->focused && brightnessIs(*horizontal, 0.8f)
                    && brightnessIs(*vertical, 0.2f),
                    "the hovered scrollbar changes brightness without affecting the other axis");
                view->SetEnabledRecursive(false);
                view->FillTransRecursive();
                tick();
                check(!horizontal->focused && !vertical->focused
                    && brightnessIs(*horizontal, 0.08f) && brightnessIs(*vertical, 0.08f),
                    "disabled scrollbar brightness comes from the state callback");
                view->SetEnabledRecursive(true);
                view->FillTransRecursive();
                leaveBars();
                auto normalConfig = defaults;
                defaults.scrollBarColorplus = 0.75f;
                defaults.onBarStateChanged = [](xx::ScrollBarBase& bar, xx::UIState state) {
                    using enum xx::UIState;
                    bar.SetColorplus(state == Highlight ? 2.f : state == Disabled ? .8f : 1.f);
                    bar.RefTrack().s9.color = state == Disabled ? 0x0000FF_rgb : WithAlpha(0x285078_rgb, 192);
                    bar.RefThumb().s9.color = state == Disabled ? 0xFF0000_rgb : WithAlpha(0xA0C8F0_rgb, 160);
                };
                view->SetDefaults(defaults);
                leaveBars();
                auto stateBrightness = brightnessIs(*horizontal, 0.75f);
                moveOnBar(*horizontal, horizontal->size * 0.5f);
                stateBrightness = stateBrightness && brightnessIs(*horizontal, 1.5f);
                view->SetEnabledRecursive(false);
                view->FillTransRecursive();
                tick();
                stateBrightness = stateBrightness && brightnessIs(*horizontal, 0.6f)
                    && horizontal->RefTrack().s9.color == 0x0000FF_rgb
                    && horizontal->RefThumb().s9.color == 0xFF0000_rgb;
                view->SetEnabledRecursive(true);
                view->FillTransRecursive();
                tick();
                check(stateBrightness && brightnessIs(*horizontal, 1.5f),
                    "scrollbar normal highlight and dark colorplus independently control state brightness");

                defaults.onStateChanged = [](xx::ScrollView& view, xx::UIState state) {
                    using enum xx::UIState;
                    auto& bars = view.barDefaults;
                    bars.scrollBarWidth = state == Highlight ? 28.f : state == Disabled ? 18.f : 22.f;
                    bars.scrollBarHeight = state == Highlight ? 20.f : state == Disabled ? 12.f : 16.f;
                    bars.scrollBarHorizontalAlpha = state == Highlight ? .85f : state == Disabled ? .3f : .55f;
                    bars.scrollBarVerticalAlpha = state == Highlight ? .95f : state == Disabled ? .4f : .65f;
                    view.RefBackground().s9.color = state == Highlight ? 0x00FF00_rgb
                        : state == Disabled ? 0x0000FF_rgb : 0xFFFFFF_rgb;
                };
                view->SetDefaults(defaults);
                view->scrollBarWidth = view->scrollBarHeight = -1.f;
                view->scrollBarAlpha[0] = view->scrollBarAlpha[1] = -1.f;
                leaveBars();
                view->SetEnabledRecursive(false);
                tick();
                auto disabledAppearanceApplied = almostEqual(horizontal->size.y, 12.f)
                    && almostEqual(vertical->size.x, 18.f) && alphaIs(*horizontal, 0.3f)
                    && alphaIs(*vertical, 0.4f) && view->RefBackground().s9.color == 0x0000FF_rgb;
                view->SetEnabledRecursive(true);
                tick();
                auto normalAppearanceRestored = almostEqual(horizontal->size.y, 16.f)
                    && almostEqual(vertical->size.x, 22.f) && alphaIs(*horizontal, 0.55f)
                    && alphaIs(*vertical, 0.65f);
                game.HandleMouseMove(view->trans()(view->size * 0.5f));
                tick();
                auto highlightAppearanceApplied = almostEqual(horizontal->size.y, 20.f)
                    && almostEqual(vertical->size.x, 28.f) && alphaIs(*horizontal, 0.85f)
                    && alphaIs(*vertical, 0.95f) && view->RefBackground().s9.color == 0x00FF00_rgb;
                leaveBars();
                check(disabledAppearanceApplied && normalAppearanceRestored && highlightAppearanceApplied
                    && almostEqual(horizontal->size.y, 16.f) && almostEqual(vertical->size.x, 22.f),
                    "ScrollView refreshes background and scrollbar state appearance during hover and disable transitions");

                defaults = normalConfig;
                view->SetDefaults(defaults);
                leaveBars();

                view->SetVerticalScrollBarEnabled(true, 30.f).SetHorizontalScrollBarAlpha(0.25f);
                defaults.scrollBarWidth = 24.f;
                defaults.scrollBarHeight = 18.f;
                defaults.scrollBarHorizontalAlpha = 0.45f;
                defaults.scrollBarVerticalAlpha = 0.75f;
                defaults.scrollBarThumb.color = 0xFFFF00_rgb;
                view->SetDefaults(defaults);
                tick();
                check(almostEqual(vertical->size.x, 30.f) && almostEqual(horizontal->size.y, 18.f)
                    && alphaIs(*horizontal, 0.25f) && alphaIs(*vertical, 0.75f)
                    && vertical->RefThumb().s9.color == 0xFFFF00_rgb,
                    "overriding one axis dimension and opacity preserves defaults on the other axis");

                auto replacement = testScrollbar;
                replacement.scrollBarWidth = 27.f;
                replacement.scrollBarHeight = 19.f;
                replacement.scrollBarHorizontalAlpha = 0.8f;
                replacement.scrollBarVerticalAlpha = 0.3f;
                replacement.scrollBarTrack.color = 0x00FF00_rgb;
                game.uiDefaults.scrollView = replacement;
                view->scrollBarsDirty = true;
                tick();
                check(view->barDefaults.scrollBarWidth == defaults.scrollBarWidth
                    && almostEqual(vertical->size.x, 30.f) && almostEqual(horizontal->size.y, 18.f)
                    && alphaIs(*horizontal, 0.25f) && alphaIs(*vertical, 0.75f)
                    && horizontal->RefTrack().s9.color == defaults.scrollBarTrack.color,
                    "replacing global defaults preserves the captured scrollbar settings and overrides");
                view->SetDefaults(replacement);
                tick();
                check(almostEqual(vertical->size.x, 30.f) && almostEqual(horizontal->size.y, 19.f)
                    && alphaIs(*horizontal, 0.25f) && alphaIs(*vertical, 0.3f)
                    && horizontal->RefTrack().s9.color == 0x00FF00_rgb
                    && view->barDefaults.scrollBarWidth == replacement.scrollBarWidth,
                    "updating the view defaults refreshes scrollbar properties and retains explicit overrides");
                clearOverrides();
                check(almostEqual(vertical->size.x, 27.f) && almostEqual(horizontal->size.y, 19.f)
                    && alphaIs(*horizontal, 0.8f) && alphaIs(*vertical, 0.3f),
                    "unset per-axis dimensions and opacity use the new view defaults");
                game.uiDefaults.scrollView = testScrollbar;
                view->SetDefaults(defaults);
                tick();

                auto customScrollbar = testScrollbar;
                customScrollbar.scrollBarWidth = 26.f;
                customScrollbar.scrollBarHeight = 20.f;
                customScrollbar.scrollBarHorizontalAlpha = 0.6f;
                customScrollbar.scrollBarVerticalAlpha = 0.4f;
                customScrollbar.scrollBarTrack.color = 0xFF0000_rgb;
                customScrollbar.scrollBarThumb.color = 0x0000FF_rgb;
                customScrollbar.scrollBarTrack.textureScale = { 2.f, 4.f };
                view->SetDefaults(customScrollbar);
                tick();
                check(view->barDefaults.scrollBarWidth == customScrollbar.scrollBarWidth
                    && almostEqual(vertical->size.x, 26.f) && almostEqual(horizontal->size.y, 20.f)
                    && alphaIs(*horizontal, 0.6f) && alphaIs(*vertical, 0.4f)
                    && horizontal->RefTrack().s9.color == 0xFF0000_rgb
                    && vertical->RefThumb().s9.color == 0x0000FF_rgb
                    && horizontal->RefTrack().s9.texScale == xx::XY{ 2.f, 4.f },
                    "a view can set independent scrollbar dimensions opacity colors and nine-slice settings");
                defaults.scrollBarWidth = 31.f;
                defaults.scrollBarTrack.color = 0x00FF00_rgb;
                view->scrollBarsDirty = true;
                tick();
                check(almostEqual(vertical->size.x, 26.f)
                    && horizontal->RefTrack().s9.color == 0xFF0000_rgb,
                    "the applied configuration is unaffected by changes to other defaults");
                view->SetVerticalScrollBarEnabled(true, 34.f).SetHorizontalScrollBarAlpha(0.2f);
                check(almostEqual(vertical->size.x, 34.f) && almostEqual(horizontal->size.y, 20.f)
                    && alphaIs(*horizontal, 0.2f) && alphaIs(*vertical, 0.4f),
                    "existing per-axis setters take priority over the view defaults");
                view->SetDefaults(defaults);
                tick();
                check(view->barDefaults.scrollBarWidth == defaults.scrollBarWidth
                    && almostEqual(vertical->size.x, 34.f) && almostEqual(horizontal->size.y, 18.f)
                    && alphaIs(*horizontal, 0.2f) && alphaIs(*vertical, 0.75f),
                    "restoring the original view defaults preserves explicit per-axis overrides");
                check(defaults.scrollBarTrack.color == 0x00FF00_rgb && defaults.scrollBarThumb.color == 0xFFFF00_rgb
                    && game.uiDefaults.slider.bar.color == sliderTrackColor
                    && game.uiDefaults.slider.block.color == sliderThumbColor,
                    "per-view scrollbar styling does not mutate the source defaults or Slider appearance");

                clearOverrides();
                view->SetHorizontalScrollBarEnabled(true, 0.f).SetVerticalScrollBarAlpha(0.f);
                check(!shown(0) && shown(1) && alphaIs(*vertical, 0.f)
                    && horizontal->size.IsZeroSimple() && !registered(0),
                    "explicit zero thickness and opacity override nonzero defaults");
                defaults.scrollBarWidth = -5.f;
                defaults.scrollBarHeight = -3.f;
                defaults.scrollBarHorizontalAlpha = -0.5f;
                defaults.scrollBarVerticalAlpha = 2.f;
                view->SetDefaults(defaults);
                clearOverrides();
                check(!shown(0) && !shown(1) && !registered(0) && !registered(1)
                    && horizontal->size.IsZeroSimple() && vertical->size.IsZeroSimple()
                    && alphaIs(*horizontal, 0.f) && alphaIs(*vertical, 1.f),
                    "invalid dimensions and opacity are clamped before use");
                defaults.scrollBarWidth = 2000.f;
                defaults.scrollBarHeight = 0.f;
                view->SetDefaults(defaults);
                tick();
                bool widthClamped = shown(1) && almostEqual(vertical->size.x, view->size.x)
                    && alphaIs(*vertical, 1.f);
                defaults.scrollBarWidth = 0.f;
                defaults.scrollBarHeight = 2000.f;
                view->SetDefaults(defaults);
                tick();
                check(widthClamped && shown(0) && almostEqual(horizontal->size.y, view->size.y)
                    && alphaIs(*horizontal, 0.f),
                    "scrollbar dimensions remain limited by their viewport axes");
                defaults = testScrollbar;
                view->SetDefaults(defaults);
                clearOverrides();

                defaults.scrollBarTrack.frame.uvRect.x = 3;
                defaults.scrollBarThumb.frame.uvRect.x = 5;
                defaults.onBarStateChanged = [](xx::ScrollBarBase& bar, xx::UIState state) {
                    auto highlight = state == xx::UIState::Highlight;
                    auto& track = bar.RefTrack().s9;
                    auto& thumb = bar.RefThumb().s9;
                    track.frame.uvRect.x = highlight ? 17 : 3;
                    thumb.frame.uvRect.x = highlight ? 19 : 5;
                    track.texScale = highlight ? xx::XY{ 2, 4 } : xx::XY{ 3, 3 };
                    thumb.color = highlight ? 0xFF0000_rgb : 0xFFFFFF_rgb;
                };
                view->SetDefaults(defaults);
                leaveBars();
                moveOnBar(*horizontal, horizontal->size * 0.5f);
                check(horizontal->focused && !vertical->focused
                    && horizontal->RefTrack().s9.frame.uvRect.x == 17
                    && horizontal->RefThumb().s9.frame.uvRect.x == 19
                    && horizontal->RefTrack().s9.texScale == xx::XY{ 2, 4 }
                    && horizontal->RefThumb().s9.color == 0xFF0000_rgb
                    && vertical->RefTrack().s9.frame.uvRect.x == 3,
                    "scrollbar hover switches complete track and thumb appearance independently for each axis");
                pressThumb(*horizontal);
                moveOnBar(*horizontal, { horizontal->size.x + 100, -100 });
                check(owns(horizontal) && horizontal->dragging && horizontal->focused
                    && horizontal->RefTrack().s9.frame.uvRect.x == 17
                    && horizontal->RefThumb().s9.color == 0xFF0000_rgb,
                    "scrollbar capture keeps highlighted track and thumb after dragging outside");
                releaseDrag();
                check(!horizontal->focused
                    && horizontal->RefTrack().s9.frame.uvRect.x == 3
                    && horizontal->RefThumb().s9.frame.uvRect.x == 5
                    && horizontal->RefTrack().s9.texScale == defaults.scrollBarTrack.textureScale
                    && horizontal->RefThumb().s9.color == defaults.scrollBarThumb.color,
                    "releasing scrollbar capture outside restores its complete normal appearance");
                view->SetDefaults(testScrollbar);
                clearOverrides();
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
            game.uiDefaults.scrollView = std::move(savedScrollDefaults);
        }

        reset();
        {
            int clicks{};
            auto buttonRoot = xx::MakeShared<xx::Node>();
            buttonRoot->InitRoot(1);
            auto plain = buttonRoot->Make<xx::Button>();
            plain->Init(2000, { -600, -200 }, 0, { 80, 40 });
            plain->onClicked = [&] { ++clicks; };
            game.HandleMouseMove(plain->trans()({ 40, 20 }));
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            check(clicks == 1, "ordinary button clicks immediately on left press");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            plain->Update();
            check(clicks == 1, "ordinary button does not click again on release or update");
            plain->onClicked = {};
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            check(!game.uiHandler && clicks == 1, "ordinary button safely accepts an empty callback");

            auto view = buttonRoot->Make<xx::ScrollView>();
            view->Init(2000, { -600, -400 }, 0, 1, { 200, 160 }, { 200, 320 });
            auto button = view->MakeContent<xx::Button>();
            button->Init(2100, { 50, 220 }, 0, { 80, 40 });
            button->onClicked = [&] { ++clicks; };
            auto start = button->trans()({ 40, 20 });
            auto press = [&](xx::XY pos) {
                clicks = 0;
                game.mousePos = pos;
                game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
                check(owns(button) && button->pressedInScissor && !clicks, "scroll button captures left press without clicking");
            };
            auto release = [&] {
                game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
                button->Update();
            };
            press(start);  // No preceding hover event.
            game.HandleMouseMove(start + xx::XY{ 3, 0 });
            check(owns(button) && !clicks, "three units of movement keep the scroll button pressed");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            check(clicks == 1, "scroll button clicks immediately on release");
            button->Update();
            check(clicks == 1 && !button->pressedInScissor, "scroll button update does not repeat the click");

            clicks = 0;
            game.HandleMouseMove(start);
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_RIGHT);
            button->Update();
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_RIGHT);
            button->Update();
            check(!clicks && !button->pressedInScissor, "right click never activates a scroll button");

            auto edge = button->trans()({ 1, 20 });
            press(edge);
            game.HandleMouseMove(button->trans()({ -1, 20 }));
            game.HandleMouseMove(edge);
            release();
            check(!clicks && !button->pressedInScissor, "leaving and reentering within one frame below the drag threshold cancels the click");
            press(start);
            button->enabled = false;
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            check(!clicks && !button->pressedInScissor && !owns(button), "disabled scroll button cancels capture on release before update");
            button->enabled = true;
            button->Update();
            check(!clicks && !button->pressedInScissor, "disabling a pressed scroll button cancels the click");
            press(start);
            button->LostFocus();
            release();
            check(!clicks && !button->pressedInScissor, "losing focus cancels a pending scroll button click");

            button->onClicked = {};
            press(start);
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            check(!button->pressedInScissor, "scroll button safely releases with an empty callback");
            button->onClicked = [&] { ++clicks; };
            press(edge);
            game.HandleMouseMove(edge - xx::XY{ 4, 0 });
            check(owns(view) && view->mouseDownPos == edge && !button->pressedInScissor,
                "one move past the button edge transfers capture and the original press position to the scroll view");
            release();
            view->Update();
            check(!clicks, "releasing a transferred drag does not click the scroll button");
            game.SetUIKeyboardHandler({});
        }

        reset();
        game.uiAutoUpdates.Clear();
        {
            auto previousDelta = game.delta;
            auto previousTime = game.time;
            xx::ScrollViewDefaults inertiaScrollbar;
            inertiaScrollbar.scrollBarWidth = inertiaScrollbar.scrollBarHeight = 16.f;
            inertiaScrollbar.scrollBarHorizontalAlpha = inertiaScrollbar.scrollBarVerticalAlpha = 1.f;
            for (auto* appearance : { &inertiaScrollbar.scrollBarTrack, &inertiaScrollbar.scrollBarThumb }) {
                appearance->frame.uvRect = { 0, 0, 16, 16 };
                appearance->textureScale = { 3, 3 };
                appearance->center = { 2, 2, 2, 2 };
                appearance->color = 0xFFFFFF_rgb;
            }
            inertiaScrollbar.scrollBarColorplus = 0.35f;
            inertiaScrollbar.onBarStateChanged = [](xx::ScrollBarBase& bar, xx::UIState state) {
                using enum xx::UIState;
                bar.SetColorplus(state == Highlight ? 1.f / .35f : state == Disabled ? .5f : 1.f);
            };
            auto inertiaRoot = xx::MakeShared<xx::Node>();
            inertiaRoot->InitRoot(1);
            auto view = inertiaRoot->Make<xx::ScrollView>();
            view->Init(2000, { -600, -400 }, 0, 1, { 200, 160 }, { 1200, 1000 }, inertiaScrollbar);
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
            auto makeConfigDefaults = [font = makeFont(), makeAppearance](float textureScale, xx::RGBA8 backgroundColor) {
                xx::UIDefaults result;
                auto initText = [&](auto& cfg) {
                    cfg.font = font;
                    cfg.paddings = { 20, 40, 20, 40 };
                };
                initText(result.labelButton);
                initText(result.dropDownList);
                initText(result.dropDownListItem);
                initText(result.slider);
                result.dropDownListItem.textColor = result.dropDownListItem.markerColor = 0xFFFFFF_rgb;
                result.dropDownListItem.selectedMarkerColor = 0x00FF00_rgb;
                result.labelButton.background = result.dropDownList.background = makeAppearance(textureScale, 0xFF0000_rgb);
                result.slider.background = makeAppearance(textureScale, 0xFFFFFF_rgb);
                result.dropDownList.popup = result.scrollView.background = makeAppearance(textureScale, backgroundColor);
                result.scrollView.backgroundPaddings = { 4, 4, 4, 4 };
                result.slider.bar = makeAppearance(textureScale, 0x0000FF_rgb);
                result.slider.block = makeAppearance(textureScale, 0xFFFF00_rgb);
                xx::Frame icon;
                icon.uvRect = { 0, 0, 8, 8 };
                result.checkBox.icon0 = result.checkBox.icon1 = result.dropDownList.icon = result.dropDownListItem.icon = icon;
                return result;
            };
            auto firstDefaults = makeConfigDefaults(1, 0xFF0000_rgb);
            auto secondDefaults = makeConfigDefaults(2, 0x0000FF_rgb);
            firstDefaults.labelButton.font = makeFont(24);
            firstDefaults.dropDownList.font = makeFont(40);
            firstDefaults.dropDownListItem.font = makeFont(44);
            firstDefaults.slider.font = makeFont(48);
            firstDefaults.labelButton.paddings = { 2, 4, 6, 8 };
            firstDefaults.dropDownList.paddings = { 4, 6, 8, 10 };
            firstDefaults.labelButton.background.color = 0xFFFF00_rgb;
            firstDefaults.dropDownList.background.color = 0xFFFF00_rgb;
            firstDefaults.labelButton.onStateChanged = [](xx::LabelButton& b, xx::UIState state) {
                b.RefBackground().s9.color = state == xx::UIState::Highlight ? 0x0000FF_rgb : 0xFFFF00_rgb;
            };
            firstDefaults.checkBox.onStateChanged = [](xx::CheckBox& b, xx::UIState state) {
                bool highlight = state == xx::UIState::Highlight;
                b.icon0.uvRect = highlight ? xx::UVRect{ 32, 0, 16, 8 } : xx::UVRect{ 0, 0, 8, 8 };
                b.icon1.uvRect = highlight ? xx::UVRect{ 48, 0, 16, 8 } : xx::UVRect{ 0, 0, 8, 8 };
                b.RefCheckMark().size = highlight ? 86.f : 90.f;
            };
            firstDefaults.dropDownList.onStateChanged = [](xx::DropDownList& b, xx::UIState state) {
                b.RefBackground().s9.color = state == xx::UIState::Highlight ? 0x0000FF_rgb : 0xFFFF00_rgb;
            };
            firstDefaults.slider.onStateChanged = [](xx::Slider& s, xx::UIState state) {
                bool highlight = state == xx::UIState::Highlight;
                s.RefBackground().s9.color = highlight ? 0xFFFF00_rgb : 0xFF0000_rgb;
                s.RefFill().s9.color = highlight ? 0x00FF00_rgb : 0x0000FF_rgb;
                s.RefThumb().s9.color = highlight ? 0xFF0000_rgb : 0xFFFF00_rgb;
                s.RefCaption().position = highlight ? xx::XY{ 8, 6 } : xx::XY{ 40, 20 };
            };
            secondDefaults.slider.bar.color = 0x00FF00_rgb;
            secondDefaults.slider.block.color = 0x0000FF_rgb;
            game.uiDefaults = firstDefaults;
            auto configRoot = xx::MakeShared<xx::Node>();
            configRoot->InitRoot(1);

            {
                auto presetDefaults = makeConfigDefaults(3, 0x0000FF_rgb);
                presetDefaults.font = makeFont(18);
                presetDefaults.slider.bar.color = 0x00FF00_rgb;
                presetDefaults.dropDownList.background.color = 0x00FF00_rgb;
                auto presetAppearance = makeAppearance(3, 0x0000FF_rgb);
                auto presetLabel = configRoot->Make<xx::Label>();
                auto presetScale9 = configRoot->Make<xx::Scale9>();
                auto presetButton = configRoot->Make<xx::Button>();
                auto presetSlider = configRoot->Make<xx::Slider>();
                auto presetDropdown = configRoot->Make<xx::DropDownList>();
                presetDropdown->items.Emplace(U"A");
                for (int pass = 0; pass < 2; ++pass) {
                    presetButton->Clear();
                    presetSlider->Clear();
                    presetDropdown->Clear();
                    presetLabel->Init(1, 0, 0, 20, 0xFFFFFF_rgb, 1, presetDefaults.font).SetText("A");
                    presetScale9->Init(1, 0, 0, { 100, 80 }, presetAppearance.frame, presetAppearance.center,
                        presetAppearance.textureScale, presetAppearance.color);
                    presetButton->Init(1, 0, 0, { 100, 80 });
                    presetSlider->Init(1, 0, 0, 100, 20, 100, 20, 0, presetDefaults.slider);
                    presetDropdown->InitBegin(1, 0, 0, { 200, 100 }, presetDefaults);
                    presetDropdown->InitEnd();
                    check(game.uiDefaults.slider.font == firstDefaults.slider.font
                        && presetLabel->txt.bmf == presetDefaults.font
                        && presetScale9->s9.color == 0x0000FF_rgb && presetScale9->s9.texScale == xx::XY{ 3, 3 }
                        && presetButton->children.Empty()
                        && presetSlider->RefFill().s9.color == 0x00FF00_rgb
                        && presetSlider->RefCaption().txt.bmf == presetDefaults.slider.font
                        && presetDropdown->RefBackground().s9.color == 0x00FF00_rgb
                        && presetDropdown->RefSelectedText().txt.bmf == presetDefaults.dropDownList.font,
                        pass == 0 ? "Init preserves explicit presets and applies the supplied drawing inputs"
                            : "repeated Init preserves explicitly supplied appearance");
                }
            }

            auto labelButton = configRoot->Make<FontButton>();
            labelButton->Init(1, 0, 0, 20, "AA");
            check(labelButton->layoutCalls == 1 && labelButton->RefText().txt.chars.len == 2
                && labelButton->size == labelButton->RefText().size + firstDefaults.labelButton.paddings.Total()
                && labelButton->RefBackground().worldSize == labelButton->worldSize
                && labelButton->indexAtUiGrid != -1 && labelButton->PosInArea(labelButton->worldMaxXY - 1),
                "LabelButton Init measures its caption and registers the full button in one layout");
            auto icon = firstDefaults.dropDownList.icon;
            auto checkbox = configRoot->Make<LayoutProbe<xx::CheckBox>>();
            checkbox->Init(1, 0, 0, { 200, 100 }, false);
            check(checkbox->layoutCalls == 1 && !checkbox->value && checkbox->children.len == 1
                && checkbox->children[0]->typeId == xx::Image::cTypeId && checkbox->children[0].pointer == &checkbox->RefCheckMark()
                && checkbox->worldSize == xx::XY{ 200, 100 } && checkbox->indexAtUiGrid != -1
                && checkbox->PosInArea(checkbox->worldMaxXY - 1),
                "CheckBox Init creates one image and registers the fixed hit area in one layout");
            {
                auto local = configRoot->Make<DerivedCheckBox>();
                auto preset = firstDefaults.checkBox;
                preset.icon1.uvRect = { 8, 0, 8, 16 };
                preset.colorplus = .75f;
                preset.onStateChanged = nullptr;
                int changes{};
                local->onValueChanged = [&](bool value) {
                    ++changes;
                    check(local->value == value && local->RefCheckMark().frame.uvRect.x == (value ? 8 : 0),
                        "CheckBox notifies after updating the value and image");
                };
                local->Init(4, 0, 0, { 16, 12 }, true, preset);
                check(local->typeId == DerivedCheckBox::cTypeId && local->IsBaseOf<xx::CheckBox>(),
                    "CheckBox Init preserves the derived type ID");
                auto& mark = local->RefCheckMark();
                check(local->value && !changes && mark.position == xx::XY{} && mark.anchor == xx::XY{}
                    && mark.size == local->size && mark.z == 5 && mark.colorplus == .75f
                    && mark.frame.uvRect.x == 8 && mark.fixedScale == xx::XY{ .75f, .75f },
                    "CheckBox starts checked with a full-area mark and no notification");
                auto layouts = local->layoutCalls;
                local->SetValue(false);
                check(!local->value && !changes && local->layoutCalls == layouts && mark.frame.uvRect.x == 8,
                    "SetValue changes only the stored value");
                local->FillTransRecursive();
                check(!changes && mark.frame.uvRect.x == 0 && mark.fixedScale == xx::XY{ 1.5f, 1.5f },
                    "layout fits the pending unchecked image without notifying");
                layouts = local->layoutCalls;
                local->SetValueEx(true);
                local->SetValueEx(true);
                check(local->value && changes == 1 && local->layoutCalls == layouts && mark.fixedScale.x == .75f,
                    "SetValueEx refits the image and notifies once without repeating a synchronized layout");
                local->SetValue(false);
                local->SetValueEx(false);
                check(!local->value && changes == 1 && mark.frame.uvRect.x == 0 && mark.fixedScale.x == 1.5f,
                    "same-value SetValueEx refreshes a pending image silently");
                local->onValueChanged = nullptr;
                local->SetValueEx(true);
                check(local->value && mark.frame.uvRect.x == 8, "SetValueEx supports an empty callback");
                local->SwapRemove();
            }
            {
                struct CheckProbe : LayoutProbe<xx::CheckBox> { int states{}; };
                auto local = configRoot->Make<CheckProbe>();
                local->BeginInit(4, 0, 0, { 120, 20 }, false);
                auto& mark = local->RefCheckMark();
                mark.position = { 118, 0 };
                mark.anchor = { 1, 0 };
                mark.size = { 16, 12 };
                mark.color = 0x00FF00_rgb;
                mark.z = 9;
                auto label = local->Make<xx::Label>();
                label->Init(10, { 3, 2 }, 0, 12, 0xFFFFFF_rgb, .6f, makeFont(24)).SetText("A");
                auto preset = firstDefaults.checkBox;
                preset.icon0.uvRect = { 4, 0, 8, 8 };
                preset.icon1.uvRect = { 8, 0, 8, 16 };
                preset.colorplus = .7f;
                preset.onStateChanged = [](xx::CheckBox& box, xx::UIState state) {
                    ++static_cast<CheckProbe&>(box).states;
                    box.SetColorplus(state == xx::UIState::Disabled ? .5f : state == xx::UIState::Highlight ? 1.25f : .7f);
                };
                local->SetDefaults(preset);
                preset = {};
                check(local->indexAtUiGrid == -1 && !local->states && mark.colorplus == .7f,
                    "SetDefaults copies brightness before layout and hit registration");
                int changes{}, clicks{};
                local->onValueChanged = [&](bool value) {
                    check(value == local->value && mark.frame.uvRect.x == (value ? 8 : 4) && clicks == changes,
                        "click updates the value and image before notifying");
                    ++changes;
                };
                local->onClicked = [&] {
                    check(changes == 1 && local->value && mark.fixedScale.x == .75f,
                        "the extra click handler runs after the value callback");
                    ++clicks;
                };
                local->Commit();
                local->Commit();
                check(local->indexAtUiGrid != -1 && !changes && !clicks && local->states == 1
                    && mark.frame.uvRect.x == 4 && mark.fixedScale.x == 1.5f,
                    "Commit applies the copied initial state once without toggling");
                local->selected = true;
                local->SetFocus();
                local->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
                check(local->value && changes == 1 && clicks == 1 && local->states == 2 && mark.colorplus == 1.25f,
                    "selection keeps the checked image highlighted after the press releases focus");
                local->Resize(1.5f);
                local->SetEnabledRecursive(false);
                local->FillTransRecursive();
                local->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
                check(local->value && changes == 1 && clicks == 1 && local->states == 3 && mark.colorplus == .5f
                    && mark.frame.uvRect.x == 8 && mark.z == 9 && mark.color == 0x00FF00_rgb && mark.anchor == xx::XY{ 1, 0 }
                    && mark.position == xx::XY{ 118, 0 } && mark.size == xx::XY{ 16, 12 } && mark.worldSize == xx::XY{ 24, 18 }
                    && local->children.len == 2 && local->children[1].pointer == label.pointer && label->txt.text == U"A"
                    && label->position == xx::XY{ 3, 2 } && label->z == 10 && label->txt.colorplus == .6f,
                    "disable overrides selection, ignores clicks and preserves custom mark and caption styling");
                local->SetEnabledRecursive(true);
                local->FillTransRecursive();
                local->onClicked = nullptr;
                local->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
                check(!local->value && changes == 2 && clicks == 1 && mark.frame.uvRect.x == 4 && mark.fixedScale.x == 1.5f
                    && local->states == 4 && mark.colorplus == 1.25f,
                    "clearing onClicked keeps toggling and restores selected brightness independently");
                local->selected = false;
                local->FillTransRecursive();
                check(local->states == 5 && mark.colorplus == .7f && label->txt.colorplus == .6f,
                    "returning to normal updates only the mark once");
                local->SwapRemove();
            }
            auto styledSlider = configRoot->Make<xx::Slider>();
            styledSlider->Init(1, 0, 0, 100, 20, 100, 20, 0);
            check(styledSlider->RefFill().size.x == 5,
                "slider starts with the initial configuration's minimum bar width");
            {
                auto local = configRoot->Make<xx::Slider>();
                local->BeginInit(4, 0, 0, 20, 5, 92, 45, .5);
                auto& track = local->RefBackground();
                auto& fill = local->RefFill();
                auto& thumb = local->RefThumb();
                auto& label = local->RefValueText();
                track.Set(makeAppearance(1, 0x0000FF_rgb));
                track.size = { 100, 8 };
                fill.position.x -= 2;
                fill.size.y = 4;
                thumb.size = 12;
                label.z = 10;
                label.txt.bmf = makeFont(24);
                label.txt.fontSize = 12;
                label.txt.color = 0x00FF00_rgb;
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
                    && label.txt.text == U"默认" && label.txt.baseScale == .5f && track.z == 4 && fill.z == 5
                    && thumb.z == 6 && label.z == 10 && thumb.position == xx::XY{ 51, 10 } && fill.size == xx::XY{ 48, 4 },
                    "Commit lays out independent slider layers and UTF-8 text without firing a change");
                local->SetFocus();
                configRoot->FillTransRecursive();
                check(formats == 1 && fill.s9.colorplus == 1.25f && label.txt.color == 0x00FF00_rgb,
                    "slider focus and parent layout preserve local styling and skip unchanged formatting");
                local->SetValueEx(0);
                check(changes == 1 && label.txt.text == U"0%" && fill.size.x == 2 && thumb.position.x == 5,
                    "a zero slider value retains the explicit fill outset");
                local->LostFocus();
                local->SetValueEx(1);
                local->Resize(1.5f);
                check(changes == 2 && formats == 3 && label.txt.text == U"100%" && label.z == 10
                    && fill.size == xx::XY{ 94, 4 } && fill.s9.colorplus == 1.f && thumb.position.x == 97
                    && thumb.worldSize == xx::XY{ 18, 18 } && track.s9.color == 0x0000FF_rgb
                    && track.worldSize == xx::XY{ 150, 12 } && styledSlider->RefFill().size.x == 5,
                    "custom slider geometry survives release, endpoint changes and scaling independently of shared defaults");
                local->SwapRemove();
            }
            {
                auto bare = configRoot->Make<xx::Slider>();
                bare->BeginInit(4, 0, 0, 20, 0, 100, 0, 0);
                auto appearance = makeAppearance(1, 0xFFFFFF_rgb);
                appearance.frame.tex = xx::MakeShared<xx::GLTexture>();
                auto& fill = bare->RefFill();
                fill.Set(appearance);
                fill.size.y = 4;
                bare->Commit();
                auto empty = !fill.s9.cacheValid && fill.visible && bare->RefValueText().txt.text.empty();
                bare->SetValue(.25).Commit();
                check(!bare->onStateChanged && empty && fill.s9.cacheValid && fill.size.x == 25 && fill.visible,
                    "a slider without labels skips a zero-width nine-slice fill and restores it on change");
                bare->SwapRemove();
            }
            {
                auto local = configRoot->Make<xx::Slider>();
                xx::UIDefaults defaults;
                defaults.slider = firstDefaults.slider;
                local->BeginInit(1, 0, 0, 100, 20, 100, 20, 0).SetDefaults(defaults.slider);
                local->RefCaption().txt.text = U"A";
                local->RefThumb().z = 31;
                local->Commit();
                defaults.slider.onStateChanged = nullptr;
                defaults.slider.bar.textureScale = 4;
                local->focused = true;
                local->FillTransRecursive();
                check(local->RefFill().size.x == 5 && local->RefFill().s9.color == 0x00FF00_rgb
                    && local->RefThumb().z == 31 && local->RefCaption().txt.chars.len == 1,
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
                check(slider->RefThumb().position == xx::XY{ 95, 50 }
                    && slider->RefThumb().worldSize == xx::XY{ 12, 12 }
                    && styledSlider->RefThumb().worldSize != slider->RefThumb().worldSize,
                    "a derived Slider keeps its own layout across value and parent updates with a common preset");
                compact->SwapRemove();
            }
            auto dropdown = configRoot->Make<xx::DropDownList>();
            dropdown->InitBegin(1, 0, 0, { 200, 100 });
            dropdown->items.Emplace(U"A");
            dropdown->InitEnd();
            check(labelButton->IsBaseOf<xx::ButtonBase>() && !labelButton->IsBaseOf<xx::Button>()
                && checkbox->IsBaseOf<xx::ButtonBase>() && !checkbox->IsBaseOf<xx::Button>(),
                "typed controls inherit button input independently from the free-form button");
            check(!firstDefaults.font
                && labelButton->RefText().txt.bmf == firstDefaults.labelButton.font
                && dropdown->RefSelectedText().txt.bmf == firstDefaults.dropDownList.font
                && styledSlider->RefCaption().txt.bmf == firstDefaults.slider.font
                && styledSlider->RefValueText().txt.bmf == firstDefaults.slider.font,
                "composed controls use their own fonts without requiring the global default font");
            check(labelButton->RefText().position == xx::XY{ 8, 6 }
                && dropdown->RefSelectedText().position == xx::XY{ 10, 8 }
                && styledSlider->RefCaption().position == xx::XY{ 40, 20 }
                && labelButton->RefBackground().s9.color == 0xFFFF00_rgb
                && dropdown->RefBackground().s9.color == 0xFFFF00_rgb
                && styledSlider->RefBackground().s9.color == 0xFF0000_rgb,
                "each control applies independent paddings and backgrounds");
            auto fixedLabelButton = configRoot->Make<FontButton>();
            fixedLabelButton->Init(1, 0, 0, { 200, 80 }, U"A");
            check(fixedLabelButton->layoutCalls == 1 && fixedLabelButton->RefText().txt.text == U"A"
                && fixedLabelButton->RefText().txt.fontSize == 72 && fixedLabelButton->size == xx::XY{ 200, 80 },
                "a fixed-size LabelButton derives its font size from the height and padding");
            {
                auto centered = configRoot->Make<LayoutProbe<xx::LabelButton>>();
                centered->BeginInit(1, { 30, 40 }, 0, { 200, 80 }).SetDefaults(firstDefaults.labelButton);
                auto& label = centered->RefText();
                label.anchor = .5f;
                label.position = centered->size * .5f;
                label.txt.fontSize = 24;
                centered->SetTextFTR("A");
                check(centered->layoutCalls == 1 && label.worldSize.x == 10,
                    "staging a LabelButton caption after defaults commits the complete layout once");
                auto center = centered->trans()(label.position);
                auto centeredAt = [&] { return label.worldMinXY + label.worldSize * .5f == center; };
                auto shortCentered = centeredAt();
                centered->SetTextFTR("AAAA");
                check(shortCentered && centeredAt() && label.worldSize.x == 40 && centered->size == xx::XY{ 200, 80 },
                    "a fixed LabelButton preserves custom text alignment and font size when the caption changes");
                centered->size = { 230, 90 };
                centered->FillTransRecursive();
                check(centered->worldSize == centered->size && centered->RefBackground().worldSize == centered->size,
                    "fixed LabelButton uses the node size for both background and hit bounds");

                auto fit = configRoot->Make<xx::LabelButton>();
                fit->Init(1, 0, 0, { 0, 80 }, "");
                check(fit->size.y == 80 && fit->RefBackground().worldSize.y == 80,
                    "an automatic-width LabelButton retains its requested height before receiving text");
                fit->SetTextFTR("A");
                auto cfg = firstDefaults.labelButton;
                cfg.paddings = { 6, 8, 10, 12 };
                cfg.font = makeFont(32);
                cfg.font->lineHeight = 36;
                fit->SetDefaults(cfg).Commit();
                auto width = fit->size.x;
                fit->SetTextFTR("AA");
                check(fit->RefText().txt.fontSize == 64 && fit->RefText().size.y == 72
                    && fit->size.y == 80 && fit->size.x > width,
                    "automatic width and a supplied height survive padding and line height changes");
                auto oldWidth = fit->worldSize.x;
                fit->SetPaddings({ 6, 8, 10, 32 }).Commit();
                check(fit->worldSize.x == oldWidth + 20 && fit->RefText().position == xx::XY{ 32, 10 }
                    && fit->RefText().txt.bmf == cfg.font && fit->RefBackground().worldSize == fit->worldSize,
                    "updating only the left padding reserves space without replacing the button style");
                auto fixedWidth = configRoot->Make<DerivedLabelButton>();
                fixedWidth->Init(1, 0, 0, 32, { 180, 0 }, "A", cfg);
                check(fixedWidth->IsBaseOf<xx::LabelButton>() && fixedWidth->worldSize == xx::XY{ 180, 52 }
                    && fixedWidth->RefBackground().worldSize == fixedWidth->worldSize,
                    "a derived LabelButton can fit its height to the text while preserving its width");
            }
            auto delayed = configRoot->Make<xx::LabelButton>();
            delayed->Init(1, 0, 0, 20, "");
            auto highlightIs = [&](xx::InteractionNode* control, xx::Scale9& background, xx::RGBA8 expected) {
                control->selected = true;
                control->FillTransRecursive();
                auto matches = background.s9.color == expected;
                control->selected = false;
                control->FillTransRecursive();
                return matches;
            };
            check(highlightIs(labelButton.pointer, labelButton->RefBackground(), 0x0000FF_rgb)
                && highlightIs(dropdown.pointer, dropdown->RefBackground(), 0x0000FF_rgb)
                && highlightIs(styledSlider.pointer, styledSlider->RefBackground(), 0xFFFF00_rgb),
                "each control applies its own highlighted background through InteractionNode");

            {
                auto& label = labelButton->RefText();
                auto cached = label.txt.chars[0].uvRect.x;
                auto original = label.txt.bmf->charArray['A'].x;
                label.txt.bmf->charArray['A'].x = original + 1;
                label.position.x += 6;
                label.z = 37;
                labelButton->SetFocus();
                configRoot->FillTransRecursive();
                labelButton->LostFocus();
                check(label.txt.chars[0].uvRect.x == cached && label.position.x == 14 && label.z == 37,
                    "hover, focus loss and parent transforms reuse glyphs and preserve manual offsets and layers");
                labelButton->SetTextFTR("AA");
                check(label.txt.chars[0].uvRect.x == original + 1, "a text update rebuilds glyphs from the font");
                label.txt.bmf->charArray['A'].x = original;
                label.position.x -= 6;
                labelButton->Commit();
            }
            auto stateFont = makeFont(40);
            stateFont->charArray['A'].x = 23;
            stateFont->charArray['A'].width = 13;
            stateFont->charArray['A'].xadvance = 18;
            for (auto control : { labelButton.pointer, fixedLabelButton.pointer }) {
                control->normalFont = control->RefText().txt.bmf;
                control->normalPadding = firstDefaults.labelButton.paddings;
                control->alternateFont = stateFont;
                control->alternatePadding = { 7, 11, 13, 17 };
                control->onStateChanged = [](xx::LabelButton& b, xx::UIState state) {
                    static_cast<FontButton&>(b).ChangeFont(state == xx::UIState::Highlight);
                };
            }
            {
                auto normal = firstDefaults.labelButton;
                normal.background.frame.tex = xx::MakeShared<xx::GLTexture>();
                normal.colorplus = 0.9f;
                auto dark = normal;
                dark.font = stateFont;
                dark.paddings = { 7, 11, 13, 17 };
                dark.background.color = 0xFF0000_rgb;
                dark.colorplus = 0.25f;
                auto stateRoot = configRoot->Make<xx::Node>();
                stateRoot->Init(1, { 300, -300 }, 0, { 2, 3 });
                auto control = stateRoot->Make<FontButton>();
                control->normalFont = normal.font;
                control->normalPadding = normal.paddings;
                control->alternateFont = dark.font;
                control->alternatePadding = dark.paddings;
                normal.onStateChanged = [](xx::LabelButton& b, xx::UIState state) {
                    bool disabled = state == xx::UIState::Disabled;
                    static_cast<FontButton&>(b).ChangeFont(disabled);
                    b.SetColorplus(disabled ? .25f : .9f);
                    b.RefBackground().s9.color = disabled ? 0xFF0000_rgb : 0xFFFF00_rgb;
                };
                control->Init(1, { 30, 40 }, 0.5f, 20, "AA", normal);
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
                    && label.worldMinXY == normalLabelMin && label.txt.bmf == normal.font
                    && background.s9.cacheValid && background.s9.colorplus == normal.colorplus
                    && background.s9.cachedQuads[0].pos == normalCachedQuad.pos
                    && background.s9.cachedQuads[0].color == normalCachedQuad.color
                    && background.s9.cachedQuads[0].colorplus == normalCachedQuad.colorplus
                    && game.uiGrid.NodeAt(control->indexAtUiGrid).aabb.from == normalGrid.from
                    && game.uiGrid.NodeAt(control->indexAtUiGrid).aabb.to == normalGrid.to,
                    "SetEnabledRecursive changes flags throughout the subtree without appearance, geometry, cache or grid updates");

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
                    && label.txt.bmf == dark.font && label.position == dark.paddings.LeftBottom()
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
                    && label.txt.bmf == normal.font && control->size == normalSize
                    && closeXY(control->worldMinXY, normalMin)
                    && background.s9.cachedQuads[0].colorplus == normal.colorplus
                    && descendantsMatchControl() && gridMatchesControl(),
                    "re-enabling also defers appearance until FillTransRecursive restores the normal layout and caches");
            }
            auto normalLabelSize = labelButton->size;
            labelButton->focused = true;
            labelButton->FillTransRecursive();
            auto& stateLabel = labelButton->RefText();
            check(stateLabel.txt.bmf == stateFont && stateLabel.txt.chars.len == 2
                && stateLabel.txt.chars[0].uvRect.x == 23
                && stateLabel.position == xx::XY{ 17, 13 }
                && stateLabel.size.x == 18.f
                && labelButton->size == (stateLabel.scale * stateLabel.size) + labelButton->alternatePadding.Total(),
                "highlight switches the entire text-button style and rebuilds cached glyphs and layout");
            labelButton->focused = false;
            labelButton->FillTransRecursive();
            check(stateLabel.txt.bmf == firstDefaults.labelButton.font
                && stateLabel.txt.chars[0].uvRect.x == 0
                && stateLabel.position == xx::XY{ 8, 6 }
                && labelButton->size == normalLabelSize,
                "leaving highlight restores the normal font glyphs paddings and auto size");
            fixedLabelButton->focused = true;
            fixedLabelButton->FillTransRecursive();
            check(fixedLabelButton->RefText().txt.fontSize == 60
                && fixedLabelButton->size == xx::XY{ 200, 80 },
                "fixed-height button derives its highlighted font size from highlighted paddings");
            fixedLabelButton->focused = false;
            fixedLabelButton->FillTransRecursive();
            check(fixedLabelButton->RefText().txt.fontSize == 72,
                "fixed-height button restores its normal font size after highlight");

            firstDefaults.checkBox.onStateChanged = nullptr;
            firstDefaults.checkBox.icon1.uvRect.x = 99;
            checkbox->RefCheckMark().z = 17;
            checkbox->focused = true;
            checkbox->FillTransRecursive();
            check(!checkbox->value && checkbox->RefCheckMark().frame.uvRect.x == 32
                && checkbox->RefCheckMark().size == xx::XY{ 86, 86 }
                && std::abs(checkbox->RefCheckMark().fixedScale.x - 86.f / 16.f) < 0.001f
                && checkbox->RefCheckMark().z == 17,
                "checkbox uses its copied highlight callback and preserves local z");
            checkbox->onValueChanged = nullptr;
            checkbox->Click();
            check(checkbox->value && checkbox->RefCheckMark().frame.uvRect.x == 48,
                "checkbox checked value selects the highlighted checked icon independently of hover");
            checkbox->focused = false;
            checkbox->FillTransRecursive();
            check(checkbox->value && checkbox->RefCheckMark().frame.uvRect.x == 0
                && checkbox->RefCheckMark().frame.uvRect.w == 8
                && checkbox->RefCheckMark().fixedScale.x == 90.f / 8.f && checkbox->RefCheckMark().z == 17,
                "leaving checkbox hover restores normal assets while preserving checked value");

            {
                struct StyledDropdown : xx::DropDownList {
                    xx::DropDownListDefaults normal, highlight;
                };
                auto probe = configRoot->Make<StyledDropdown>();
                probe->InitBegin(1, 0, 0, { 200, 100 }, firstDefaults);
                probe->items.Emplace(U"A");
                probe->normal = probe->highlight = firstDefaults.dropDownList;
                probe->highlight.font = stateFont;
                probe->highlight.paddings = { 5, 7, 9, 11 };
                probe->highlight.icon.uvRect = { 64, 0, 16, 8 };
                probe->highlight.background.color = 0x0000FF_rgb;
                probe->onStateChanged = [](xx::DropDownList& list, xx::UIState state) {
                    auto& self = static_cast<StyledDropdown&>(list);
                    self.SetAppearance(state == xx::UIState::Highlight ? self.highlight : self.normal);
                };
                probe->InitEnd();
                probe->focused = true;
                probe->FillTransRecursive();
                check(probe->RefBackground().s9.color == 0x0000FF_rgb
                    && probe->RefArrow().frame.uvRect.x == 64
                    && probe->RefArrow().position == xx::XY{ 193, 9 }
                    && probe->RefSelectedText().txt.bmf == stateFont
                    && probe->RefSelectedText().txt.chars[0].uvRect.x == 23
                    && probe->RefSelectedText().position == xx::XY{ 11, 9 },
                    "dropdown hover switches arrow font glyphs and paddings with its background");
                probe->focused = false;
                probe->FillTransRecursive();
                check(probe->RefArrow().frame.uvRect.x == 0
                    && probe->RefSelectedText().position == xx::XY{ 10, 8 }
                    && probe->RefSelectedText().txt.bmf == firstDefaults.dropDownList.font,
                    "dropdown mouse leave restores its complete normal style");
                probe->SwapRemove();
            }

            firstDefaults.slider.onStateChanged = nullptr;
            styledSlider->RefThumb().z = 19;
            styledSlider->RefThumb().size = 10;
            styledSlider->focused = true;
            styledSlider->FillTransRecursive();
            check(styledSlider->RefFill().size.x == 5
                && styledSlider->RefFill().s9.color == 0x00FF00_rgb
                && styledSlider->RefThumb().s9.color == 0xFF0000_rgb
                && styledSlider->RefCaption().txt.bmf == firstDefaults.slider.font
                && styledSlider->RefCaption().position == xx::XY{ 8, 6 },
                "slider uses its copied callback and retains the initial font and minimum fill width");
            styledSlider->SetValue(.5).FillTransRecursive();
            check(styledSlider->RefFill().size.x == 50 && styledSlider->RefThumb().position.x == 70
                && styledSlider->RefThumb().s9.color == 0xFF0000_rgb && styledSlider->RefThumb().z == 19
                && styledSlider->RefThumb().size == xx::XY{ 10, 10 },
                "slider value updates preserve highlight and custom thumb geometry");
            styledSlider->focused = false;
            styledSlider->SetValue(0).FillTransRecursive();
            check(styledSlider->RefFill().size.x == 5
                && styledSlider->RefFill().s9.color == 0x0000FF_rgb
                && styledSlider->RefThumb().s9.color == 0xFFFF00_rgb
                && styledSlider->RefCaption().position == xx::XY{ 40, 20 },
                "slider mouse leave restores its normal bar block geometry and paddings");

            game.uiDefaults = secondDefaults;
            styledSlider->FillTransRecursive();
            check(styledSlider->RefFill().size.x == 5 && styledSlider->RefFill().s9.color == 0x0000FF_rgb
                && styledSlider->RefCaption().txt.bmf == firstDefaults.slider.font && styledSlider->onStateChanged,
                "changing the defaults after Init leaves the slider's drawing inputs and callback intact");
            styledSlider->SetDefaults(secondDefaults.slider).Commit();
            check(!styledSlider->onStateChanged && styledSlider->RefFill().size.x == 9
                && styledSlider->RefFill().s9.color == 0x00FF00_rgb
                && styledSlider->RefThumb().s9.color == 0x0000FF_rgb
                && styledSlider->RefCaption().txt.bmf == secondDefaults.slider.font
                && styledSlider->RefBackground().s9.color == secondDefaults.slider.background.color,
                "explicit SetDefaults replaces slider geometry, font and callback");
            game.uiDefaults = firstDefaults;
            styledSlider->SetDefaults(firstDefaults.slider).Commit();

            auto layoutTarget = configRoot->Make<xx::Node>();
            auto layoutFont = makeFont();
            xx::Layouter layout;
            layout.SetFont(layoutFont).InitBegin(layoutTarget, 1, 0, 0, 200).Text(U"AA", 20).InitEnd();
            check(layoutTarget->At<xx::Label>(0).txt.bmf == layoutFont && !firstDefaults.font,
                "Layouter uses its own font while the default font is empty");
            auto standaloneFont = makeFont(16);
            game.uiDefaults.font = firstDefaults.font = standaloneFont;
            auto standaloneLabel = configRoot->Make<xx::Label>();
            standaloneLabel->Init(1, 0, 0, 20).SetText("AA");
            auto explicitLabel = configRoot->Make<xx::Label>();
            auto explicitFont = makeFont(36);
            explicitLabel->Init(1, 0, 0, 20, 0xFFFFFF_rgb, 1, explicitFont).SetText("AA");
            auto overrideTarget = configRoot->Make<xx::Node>();
            game.uiDefaults = secondDefaults;
            layout.InitBegin(overrideTarget, 1, 0, 0, 200)
                .Text(U"AA", 20, 0, 0xFFFFFF_rgb, 1, xx::VAligns::Center, 0, standaloneFont).EndLine()
                .Text(U"AA", 20).InitEnd();
            game.uiDefaults = firstDefaults;
            check(standaloneLabel->txt.bmf == standaloneFont
                && explicitLabel->txt.bmf == explicitFont
                && xx::Label::Calc(20, 200, U"AA").width == standaloneLabel->size.x
                && layoutTarget->At<xx::Label>(0).txt.bmf == layoutFont
                && layoutTarget->At<xx::Label>(0).size.x != standaloneLabel->size.x
                && overrideTarget->At<xx::Label>(0).txt.bmf == standaloneFont
                && overrideTarget->At<xx::Label>(1).txt.bmf == layoutFont
                && layout.bmf == layoutFont
                && labelButton->RefText().txt.bmf == firstDefaults.labelButton.font,
                "Layouter keeps its local font across default changes and accepts a per-text font override");
            firstDefaults.font.Reset();
            game.uiDefaults.font.Reset();

            auto defaultScale9 = configRoot->Make<xx::Scale9>();
            auto scale9Appearance = makeAppearance(1, 0xFF0000_rgb);
            defaultScale9->Init(1, 0, 0, { 100, 80 }, scale9Appearance.frame, scale9Appearance.center,
                scale9Appearance.textureScale, scale9Appearance.color);
            auto explicitScale9 = configRoot->Make<xx::Scale9>();
            auto explicitFrame = icon;
            explicitScale9->Init(1, 0, 0, { 100, 80 }, explicitFrame, { 1, 1, 4, 4 }, { 4, 5 }, 0x0000FF_rgb);
            explicitFrame.uvRect.w = 32;
            scale9Appearance.color = 0xFFFF00_rgb;
            defaultScale9->FillTransRecursive();
            check(defaultScale9->s9.color == 0xFF0000_rgb
                && defaultScale9->s9.center.x == 2 && defaultScale9->s9.center.y == 2
                && defaultScale9->s9.center.w == 2 && defaultScale9->s9.center.h == 2
                && explicitScale9->s9.frame.uvRect.w == 8
                && explicitScale9->s9.texScale == xx::XY{ 4, 5 }
                && explicitScale9->s9.color == 0x0000FF_rgb,
                "Scale9 copies explicitly supplied drawing parameters as local snapshots");
            defaultScale9->Set(scale9Appearance.frame, scale9Appearance.center,
                scale9Appearance.textureScale, scale9Appearance.color);
            defaultScale9->FillTrans();
            check(defaultScale9->s9.color == 0xFFFF00_rgb,
                "Scale9 explicitly applies the changed local appearance through Set");

            auto styledScrollView = configRoot->Make<xx::ScrollView>();
            styledScrollView->Init(1, { 20, 30 }, { 0, 1 }, 1, { 100, 80 }, { 160, 120 }, firstDefaults.scrollView);
            auto viewBackground = &styledScrollView->RefBackground();
            check(styledScrollView->children[0]->typeId == xx::Node::cTypeId
                && viewBackground->parent.TryGetPointer() == styledScrollView.pointer
                && viewBackground->scissor.TryGetPointer() == styledScrollView.pointer
                && viewBackground->inParentArea == false
                && viewBackground->position == xx::XY{ -4, 84 }
                && viewBackground->size == xx::XY{ 108, 88 }
                && viewBackground->s9.color == 0xFF0000_rgb,
                "ScrollView draws its independently configured background outside the content clip");
            styledScrollView->SetDefaults(secondDefaults.scrollView);
            check(viewBackground->s9.color == 0x0000FF_rgb
                && viewBackground->size == xx::XY{ 108, 88 },
                "ScrollView background follows explicitly applied defaults");

            {
                auto backgroundConfig = makeConfigDefaults(1, 0xFF0000_rgb).scrollView;
                backgroundConfig.colorplus = 0.72f;
                backgroundConfig.onStateChanged = [](xx::ScrollView& view, xx::UIState state) {
                    view.SetColorplus(state == xx::UIState::Disabled ? 0.19f : 0.72f);
                };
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
                backgroundView->Init(3, { 20, 30 }, { 0, 1 }, 1, { 100, 80 }, { 160, 120 }, backgroundConfig);
                auto background = &backgroundView->RefBackground();
                auto initializedBackground = background->s9.color == 0xFF0000_rgb;
                backgroundConfig.background.color = 0x00FF00_rgb;
                for (int i = 0; i < 3; ++i) backgroundView->Draw();
                check(initializedBackground && background->s9.color == 0xFF0000_rgb,
                    "ScrollView Draw preserves the background cache until an explicit refresh");
                backgroundView->FillTrans();
                check(background->s9.color == 0xFF0000_rgb, "layout does not reread the source ScrollView defaults");
                backgroundView->SetDefaults(backgroundConfig);
                backgroundView->Draw();
                check(background->s9.color == 0x00FF00_rgb,
                    "ScrollView SetDefaults explicitly applies new background colors");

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

                backgroundConfig.scrollBarTrack = backgroundConfig.scrollBarThumb = backgroundConfig.background;
                backgroundConfig.onStateChanged = [](xx::ScrollView& view, xx::UIState state) {
                    using enum xx::UIState;
                    auto& bars = view.barDefaults;
                    bars.scrollBarWidth = bars.scrollBarHeight = state == Disabled ? 12.f : state == Highlight ? 10.f : 8.f;
                    bars.scrollBarHorizontalAlpha = bars.scrollBarVerticalAlpha =
                        state == Disabled ? 0.3f : state == Highlight ? 0.6f : 0.8f;
                    auto padding = state == Disabled ? 8.f : state == Highlight ? 6.f : 4.f;
                    view.backgroundPaddings = { padding, padding, padding, padding };
                    view.RefBackground().s9.color = state == Disabled ? 0xFFFF00_rgb
                        : state == Highlight ? 0x0000FF_rgb : 0x00FF00_rgb;
                    view.SetColorplus(state == Disabled ? 0.19f : state == Highlight ? 1.2f : 0.72f);
                };
                backgroundConfig.scrollBarColorplus = 1.f;
                backgroundConfig.onBarStateChanged = [](xx::ScrollBarBase& bar, xx::UIState state) {
                    using enum xx::UIState;
                    bar.SetColorplus(state == Disabled ? 0.2f : state == Highlight ? 0.7f : 0.4f);
                };
                backgroundView->SetDefaults(backgroundConfig);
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
                auto completeViewStates = viewStateIs(0x00FF00_rgb, { 108, 88 }, 0.72f, 8.f, 0.8f, 0.4f);
                backgroundView->selected = true;
                refreshViewState();
                completeViewStates = completeViewStates
                    && viewStateIs(0x0000FF_rgb, { 112, 92 }, 1.2f, 10.f, 0.6f, 0.4f);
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
                    && background->s9.color == 0x0000FF_rgb
                    && horizontalBar->size.y == 10.f && verticalBar->size.x == 10.f,
                    "selected ScrollView keeps each scrollbar hover appearance independent of the view state");
                game.mousePos = backgroundView->trans()({ -20, -20 });
                backgroundView->focused = true;
                backgroundView->SetEnabledRecursive(false);
                refreshViewState();
                completeViewStates = completeViewStates
                    && viewStateIs(0xFFFF00_rgb, { 116, 96 }, 0.19f, 12.f, 0.3f, 0.2f);
                backgroundView->SetEnabledRecursive(true);
                backgroundView->focused = true;
                backgroundView->selected = false;
                refreshViewState();
                completeViewStates = completeViewStates
                    && viewStateIs(0x0000FF_rgb, { 112, 92 }, 1.2f, 10.f, 0.6f, 0.4f);
                backgroundView->focused = false;
                refreshViewState();
                check(completeViewStates
                    && viewStateIs(0x00FF00_rgb, { 108, 88 }, 0.72f, 8.f, 0.8f, 0.4f),
                    "ScrollView states select background scrollbar geometry and opacity while idle bars stay normal and disabled takes precedence");
                backgroundView->SetHorizontalScrollBarEnabled(false).SetVerticalScrollBarEnabled(false);

                auto replacementBackground = makeConfigDefaults(2, 0x0000FF_rgb).scrollView;
                backgroundView->SetDefaults(replacementBackground);
                auto immediateUpdates = background->s9.color == 0x0000FF_rgb;
                backgroundView->Resize({ -10, 40 }, { 2, 3 });
                immediateUpdates = immediateUpdates && background->s9.pos == xx::XY{ -18, -212 };
                backgroundRoot->Resize({ 100, -50 }, { 2, 2 });
                check(immediateUpdates && background->s9.pos == xx::XY{ 64, -474 }
                    && background->s9.size == xx::XY{ 108, 88 }
                    && background->s9.scale == xx::XY{ 4, 6 }
                    && background->s9.texScale == xx::XY{ 2, 2 },
                    "ScrollView defaults and parent transform updates refresh the background immediately");

                auto previousBackground = backgroundView->children[1];
                backgroundView->Init(3, { -10, 40 }, { 0, 1 }, { 2, 3 }, { 100, 80 }, { 160, 120 }, replacementBackground);
                background = &backgroundView->RefBackground();
                check(backgroundView->children.len == 2
                    && background != previousBackground.pointer
                    && background->s9.pos == xx::XY{ 64, -474 }
                    && background->s9.color == 0x0000FF_rgb,
                    "ScrollView reinitialization immediately prepares its replacement background");
            }
            auto baseButton = configRoot->Make<xx::Button>();
            baseButton->Init(1, 0, 0, { 100, 80 });
            check(baseButton->children.Empty(), "Button initialization creates no drawing children");
            baseButton->selected = true;
            baseButton->FillTransRecursive();
            baseButton->SetEnabledRecursive(false);
            check(baseButton->children.Empty(), "Button state changes create no drawing children");
            game.uiDefaults = secondDefaults;
            secondDefaults.dropDownList.popup.color = 0xFFFF00_rgb;
            secondDefaults.dropDownList.popup.textureScale = 3;
            secondDefaults.dropDownListItem.font = makeFont(24);
            secondDefaults.dropDownListItem.paddings = { 1, 2, 3, 4 };
            secondDefaults.dropDownListItem.textColor = 0x0000FF_rgb;
            secondDefaults.dropDownListItem.selectedMarkerColor = 0xFFFF00_rgb;
            check(defaultScale9->s9.color == 0xFFFF00_rgb
                && styledSlider->RefFill().s9.color == 0x0000FF_rgb,
                "replacing the defaults preserves existing Scale9 and Slider drawing inputs");
            defaultScale9->FillTransRecursive();
            explicitScale9->FillTransRecursive();
            check(defaultScale9->s9.color == 0xFFFF00_rgb
                && defaultScale9->s9.texScale == xx::XY{ 1, 1 }
                && explicitScale9->s9.color == 0x0000FF_rgb
                && explicitScale9->s9.texScale == xx::XY{ 4, 5 },
                "Scale9 retains its local appearance after the default is replaced");
            defaultScale9->SetEnabledRecursive(false);
            defaultScale9->FillTransRecursive();
            check(defaultScale9->s9.color == 0xFFFF00_rgb
                && defaultScale9->s9.texScale == xx::XY{ 1, 1 },
                "disabling drawing nodes leaves local inputs unchanged");
            auto secondAppearance = makeAppearance(7, 0xFFFFFF_rgb);
            defaultScale9->Set(secondAppearance.frame, secondAppearance.center,
                secondAppearance.textureScale, secondAppearance.color);
            defaultScale9->FillTrans();
            check(defaultScale9->s9.color == 0xFFFFFF_rgb
                && defaultScale9->s9.texScale == xx::XY{ 7, 7 }
                && explicitScale9->s9.color == 0x0000FF_rgb
                && explicitScale9->s9.texScale == xx::XY{ 4, 5 },
                "Scale9 explicitly applies a new local appearance independently of its applied defaults");
            explicitScale9->Set(explicitFrame, { 1, 1, 4, 4 }, { 2, 4 }, 0x00FF00_rgb);
            explicitScale9->FillTrans();
            check(explicitScale9->s9.frame.uvRect.w == 32
                && explicitScale9->s9.color == 0x00FF00_rgb
                && secondAppearance.color == 0xFFFFFF_rgb && secondAppearance.textureScale == xx::XY{ 7, 7 }
                && defaultScale9->s9.color == 0xFFFFFF_rgb && defaultScale9->s9.texScale == xx::XY{ 7, 7 },
                "explicit Set updates one node without changing another node or its source appearance");
            delayed->SetTextFTR("A");
            check(delayed->RefText().txt.bmf == firstDefaults.labelButton.font,
                "delayed button text uses the font copied at initialization");
            delayed->SetDefaults(secondDefaults.labelButton).SetTextFTR("A");
            check(delayed->RefText().txt.bmf == secondDefaults.labelButton.font,
                "delayed button text follows explicitly reapplied defaults");
            labelButton->SetTextFTR("AA");
            check(labelButton->RefText().txt.bmf == firstDefaults.labelButton.font
                && labelButton->size == normalLabelSize,
                "LabelButton text updates retain the copied configuration's font paddings and auto size");
            styledSlider->FillTransRecursive();
            check(styledSlider->RefFill().size.x == 5
                && styledSlider->RefFill().s9.color == 0x0000FF_rgb
                && styledSlider->RefThumb().s9.color == 0xFFFF00_rgb,
                "slider layout retains its initial geometry and drawing inputs");
            checkbox->FillTransRecursive();
            check(checkbox->onStateChanged && checkbox->RefCheckMark().frame.uvRect.x == 0,
                "changing defaults after Init leaves the checkbox icon and callback intact");
            secondDefaults.checkBox.icon1.uvRect.x = 24;
            secondDefaults.checkBox.colorplus = .65f;
            checkbox->SetDefaults(secondDefaults.checkBox).Commit();
            check(!checkbox->onStateChanged && checkbox->RefCheckMark().frame.uvRect.x == 24
                && checkbox->RefCheckMark().colorplus == .65f && checkbox->RefCheckMark().z == 17,
                "explicit SetDefaults replaces the checked icon, brightness and callback without resetting z");
            // The headless test skips window creation. Popup placement needs screen bounds.
            auto savedMin = game.worldMinXY, savedMax = game.worldMaxXY;
            game.worldMinXY = -game.windowSize * .5f;
            game.worldMaxXY = game.windowSize * .5f;
            {
                {
                    auto local = firstDefaults;
                    local.dropDownList.popup.borderFrame.uvRect = { 73, 0, 48, 48 };
                    local.dropDownList.popup.borderColor = 0xFF0000_rgb;
                    dropdown->SetDefaults(local).FillTransRecursive();
                }
                dropdown->PopList();
                auto capturedItem = dropdown->ItemsAt(0);
                check(dropdown->RefPopupBackground().s9.color == firstDefaults.dropDownList.popup.color
                    && dropdown->RefPopupBackground().s9.texScale.x == 1
                    && dropdown->RefPopupBackground().s9.borderFrame.uvRect.x == 73
                    && dropdown->RefPopupBackground().s9.borderColor == 0xFF0000_rgb
                    && capturedItem->RefText().txt.bmf == firstDefaults.dropDownListItem.font,
                    "delayed dropdown popup and items retain local defaults after they leave scope");
                dropdown->RefPopupDismissArea().RequestDismiss();

                auto local = secondDefaults;
                local.dropDownList.font = stateFont;
                local.dropDownListItem.onStateChanged = [](xx::DropDownListItem& row, xx::UIState state) {
                    auto cfg = row.owner->itemDefaults;
                    if (state == xx::UIState::Highlight) {
                        cfg.font = row.owner->RefSelectedText().txt.bmf;
                        cfg.paddings = { 5, 7, 9, 11 };
                        cfg.icon.uvRect = { 70, 0, 16, 8 };
                        cfg.textColor = cfg.selectedMarkerColor = 0xFF0000_rgb;
                    }
                    row.SetAppearance(cfg);
                };
                dropdown->SetDefaults(local).FillTransRecursive();
                dropdown->PopList();
                check(dropdown->RefPopupBackground().s9.color == 0xFFFF00_rgb
                    && dropdown->RefPopupBackground().s9.texScale.x == 3
                    && dropdown->RefPopupBackground().s9.borderFrame.uvRect.data == 0,
                    "dropdown popup uses explicitly reassigned inputs independently from Scale9 defaults");
                auto item = dropdown->ItemsAt(0);
                check(item->RefText().txt.bmf == secondDefaults.dropDownListItem.font
                    && item->RefSelectionMarker().position == xx::XY{ 4, 3 }
                    && item->RefSelectionMarker().color == 0xFFFF00_rgb
                    && item->RefText().txt.color == 0x0000FF_rgb,
                    "dropdown items use their own font, paddings and marker colors");
                item->SetHighLight(true);
                check(item->RefText().txt.color == 0xFF0000_rgb
                    && item->RefText().txt.bmf == stateFont
                    && item->RefText().txt.chars[0].uvRect.x == 23
                    && item->RefSelectionMarker().position == xx::XY{ 11, 9 }
                    && item->RefSelectionMarker().frame.uvRect.x == 70
                    && item->RefSelectionMarker().color == 0xFF0000_rgb
                    && std::abs(item->RefSelectionMarker().fixedScale.x - 86.f / 16.f) < 0.001f,
                    "dropdown item hover applies its complete font glyph icon layout and selected marker style");
                item->SetHighLight(false);
                check(item->RefText().txt.color == 0x0000FF_rgb
                    && item->RefText().txt.bmf == secondDefaults.dropDownListItem.font
                    && item->RefText().txt.chars[0].uvRect.x == 0
                    && item->RefSelectionMarker().position == xx::XY{ 4, 3 }
                    && item->RefSelectionMarker().frame.uvRect.x == 0
                    && item->RefSelectionMarker().color == 0xFFFF00_rgb,
                    "dropdown item mouse leave restores all normal style fields without losing selection");
                dropdown->RefPopupDismissArea().RequestDismiss();
            }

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
                        if (!closeBrightness(static_cast<xx::Label*>(child.pointer)->txt.colorplus, expected)) return false;
                    }
                    else if (child->IsBaseOf<xx::Image>()) {
                        if (!closeBrightness(static_cast<xx::Image*>(child.pointer)->colorplus, expected)) return false;
                    }
                }
                return true;
            };
            {
                // Exercise the gallery's actual builders and callbacks without a renderer.
                auto oldFont = game.font0;
                auto oldDefaultFont = game.uiDefaults.font, oldButtonFont = game.uiDefaults.labelButton.font;
                auto& atlas = game.tp_base;
                auto oldHeart = atlas.ui_heart, oldGear = atlas.ui_gear;
                game.font0 = makeFont(16);
                game.font0->charArray['A'].xadvance = 8;
                game.font0->charArray.fill(game.font0->charArray['A']);
                game.uiDefaults.font = game.uiDefaults.labelButton.font = game.font0;
                atlas.ui_heart.uvRect = { 0, 0, 32, 32 };
                atlas.ui_gear.uvRect = { 0, 0, 64, 32 };
                SceneUI gallery;
                gallery.ui.Emplace()->InitRoot(1);
                gallery.status = gallery.ui->Make<xx::Label>();
                gallery.status->Init(1, 0);
                auto icons = gallery.ui->Make<xx::Node>();
                auto captions = gallery.ui->Make<xx::Node>();
                gallery.InitButtonWithIcon(icons->Init());
                gallery.InitLabelButtonWithIcon(captions->Init());
                auto action = [](xx::Node& card, std::u32string_view caption) {
                    for (auto& node : card.children) {
                        if (node->typeId != xx::LabelButton::cTypeId) continue;
                        auto& button = *static_cast<xx::LabelButton*>(node.pointer);
                        if (button.RefText().txt.text == caption) return button.OnMouseDown(GLFW_MOUSE_BUTTON_LEFT) == 1;
                    }
                    return false;
                };
                auto& iconCard = icons->At<xx::Node>(3);
                auto plain = iconCard.FindFirstType<xx::Button>();
                auto& border = plain->At<xx::Scale9>(0);
                auto& picture = plain->At<xx::Image>(1);
                check(plain->worldSize == picture.worldSize && border.worldSize == plain->worldSize + 12
                    && border.worldMinXY == plain->worldMinXY - 6 && !plain->PosInArea(border.worldMinXY),
                    "the gallery icon border extends beyond the clickable button");
                plain->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
                check(plain->selected && action(iconCard, U"Swap icon")
                    && picture.frame.uvRect.data == atlas.ui_gear.uvRect.data
                    && picture.fixedScale == xx::XY{ 72.f / 64 } && childBrightnessIs(plain, 3.5f),
                    "swapping in a wide icon refits it uniformly and preserves the highlighted border");
                check(action(iconCard, U"Enable / disable") && childBrightnessIs(plain, .5f)
                    && !plain->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT) && plain->selected
                    && action(iconCard, U"Enable / disable") && childBrightnessIs(plain, 3.5f),
                    "the disabled icon rejects clicks and restores its selection when enabled");

                auto fixed = captions->At<xx::Node>(1).FindFirstType<xx::LabelButton>();
                check(fixed->worldSize == xx::XY{ 400, 52 } && fixed->RefText().txt.fontSize == 28
                    && fixed->At<xx::Image>(2).worldSize == xx::XY{ 32, 32 } && childBrightnessIs(fixed, 1.f),
                    "the gallery fixed-size LabelButton sizes its icon independently from the caption");
                auto& textCard = captions->At<xx::Node>(3);
                auto sample = textCard.FindFirstType<xx::LabelButton>();
                auto& image = sample->At<xx::Image>(2);
                auto originalSize = sample->worldSize;
                auto originalPosition = image.worldMinXY;
                check(image.worldMaxXY.x + 12 == sample->RefText().worldMinXY.x
                    && sample->RefText().worldMaxXY.x + 18 == sample->worldMaxXY.x
                    && sample->PosInArea(image.worldMinXY) && sample->worldSize.y == 44,
                    "the gallery LabelButton reserves left padding for its icon inside the hit area");
                sample->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
                check(sample->selected && childBrightnessIs(sample, 3.5f)
                    && action(textCard, U"Enable / disable") && childBrightnessIs(sample, .5f)
                    && !sample->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT),
                    "the gallery icon, text and background share selected and disabled states");
                check(action(textCard, U"Change content") && sample->RefText().txt.text == U"Settings"
                    && image.frame.uvRect.data == atlas.ui_gear.uvRect.data && image.worldMinXY == originalPosition
                    && image.fixedScale == xx::XY{ 28.f / 64 }
                    && sample->worldSize.x < originalSize.x && sample->worldSize.y == originalSize.y
                    && sample->RefBackground().worldSize == sample->worldSize && childBrightnessIs(sample, .5f),
                    "replacing the disabled caption and icon resizes the background and hit area together");
                check(action(textCard, U"Change content") && sample->worldSize == originalSize
                    && action(textCard, U"Enable / disable") && childBrightnessIs(sample, 3.5f),
                    "restoring the original content and enabling the button restores its width and highlight");

                auto lists = gallery.ui->Make<xx::Node>();
                auto savedScroll = game.uiDefaults.scrollView;
                game.uiDefaults.scrollView.scrollBarWidth = 16;
                game.uiDefaults.scrollView.scrollBarVerticalAlpha = 1;
                gallery.InitDropDownList(lists->Init());
                game.uiDefaults.scrollView = savedScroll;
                auto listAt = [&](int slot) { return lists->At<xx::Node>(slot).FindFirstType<xx::DropDownList>(); };
                auto color = listAt(0), longList = listAt(1), limited = listAt(2), locked = listAt(3);
                check(action(*lists->children[0], U"Next item") && color->RefSelectedText().txt.text == U"Green",
                    "the gallery cycles the short dropdown selection");
                longList->Click();
                check(longList->IsOpen() && !longList->popupAbove && longList->selectedIndex == 18
                    && longList->RefPopupScrollView().scrollBars[1]->visible,
                    "the gallery opens the preselected long list downward with a scrollbar");
                check(gallery.HandleESC() && !longList->IsOpen(), "Escape dismisses the gallery dropdown");
                auto changedLimit = action(*lists->children[2], U"Limit 96 / 144 px");
                limited->Click();
                check(changedLimit && limited->IsOpen() && limited->popupAbove && limited->RefPopupScrollView().size.y == 96,
                    "the gallery height button limits the upward popup to two rows");
                limited->CloseList();
                locked->Click();
                check(!locked->IsOpen() && action(*lists->children[3], U"Enable / disable")
                    && locked->enabled && locked->selectedIndex == 1,
                    "the gallery enables a disabled dropdown without changing its selection");

                gallery.OpenModal(false);
                check(gallery.HandleESC() && gallery.modal && !game.IsUIInputAllowed(plain),
                    "gallery blocked ESC keeps the modal open and excludes underlying controls");
                gallery.CloseModal();
                check(!gallery.modal && game.IsUIInputAllowed(plain), "gallery CloseModal restores input");
                gallery.OpenModal(true);
                check(gallery.HandleESC() && !gallery.modal && game.IsUIInputAllowed(plain),
                    "gallery ESC closes a dismissible modal and restores input");
                gallery.CloseModal();

                // Let a broken page switch fail the check instead of hanging or dereferencing missing tabs.
                gallery.tabs.fill(xx::WeakFromThis(fixed));
                gallery.pageTitle = gallery.pageDescription = gallery.pageNumber = gallery.status;
                auto blocker = gallery.ui->Make<xx::Background>();
                int attempts{};
                blocker->Init(5000, {}).onOutsideClicked = [&] {
                    if (++attempts > 1) blocker->SwapRemove();
                };
                gallery.SetPage(0);
                check(attempts == 1 && gallery.activePage == -1 && blocker->parent,
                    "gallery SetPage stops after one refused dismissal and leaves the page unchanged");
                atlas.ui_heart = oldHeart;
                atlas.ui_gear = oldGear;
                game.font0 = oldFont;
                game.uiDefaults.font = oldDefaultFont;
                game.uiDefaults.labelButton.font = oldButtonFont;
            }
            {
                xx::UIDefaults defaults;
                auto background = makeAppearance(1, 0xFFFFFF_rgb);
                defaults.FillSettings<1.f, 3.5f, .5f>(makeFont(), 0xFFFFFF_rgb, background, { 2, 4, 2, 4 },
                    background, background, background, icon, icon, icon, icon);
                auto box = configRoot->Make<xx::CheckBox>();
                auto range = configRoot->Make<xx::Slider>();
                box->enabled = false;
                box->selected = range->selected = true;
                box->Init(1, 0, 0, { 100, 20 }, false, defaults.checkBox);
                range->Init(1, 0, 0, 20, 20, 100, 20, .5, defaults.slider);
                check(childBrightnessIs(box.pointer, .5f) && childBrightnessIs(range.pointer, 3.5f),
                    "FillSettings default callbacks apply initial disabled and selected states to every part");
                defaults.FillSettings<1.f, 2.f, .5f>(makeFont(), 0xFFFFFF_rgb, background, { 2, 4, 2, 4 },
                    background, background, background, icon, icon, icon, icon);
                box->enabled = true;
                box->FillTransRecursive();
                range->selected = false;
                range->FillTransRecursive();
                check(childBrightnessIs(box.pointer, 3.5f) && childBrightnessIs(range.pointer, 1.f),
                    "refilling defaults leaves existing checkbox and slider brightness callbacks unchanged");
                range->selected = true;
                range->SetDefaults(defaults.slider).Commit();
                box->SetDefaults(defaults.checkBox).Commit();
                check(childBrightnessIs(box.pointer, 2.f) && childBrightnessIs(range.pointer, 2.f),
                    "SetDefaults explicitly installs replacement callbacks even for an unchanged highlight");
                box->SwapRemove();
                range->SwapRemove();
            }
            auto checkControlStates = [&](auto* control, auto cfg, xx::Scale9& background, std::string_view name) {
                cfg.onStateChanged = [](auto& c, xx::UIState state) {
                    bool disabled = state == xx::UIState::Disabled;
                    bool highlighted = state == xx::UIState::Highlight;
                    c.SetColorplus(disabled ? .3f : highlighted ? 1.25f : .8f);
                    auto& bg = c.RefBackground().s9;
                    bg.frame.uvRect.x = disabled ? 61 : 0;
                    bg.borderFrame.uvRect = { uint16_t(disabled ? 73 : highlighted ? 72 : 71), 0, 48, 48 };
                    bg.borderColor = disabled ? 0x0000FF_rgb : highlighted ? 0x00FF00_rgb : 0xFF0000_rgb;
                };
                if constexpr (requires { control->SetDefaults(cfg); }) control->SetDefaults(cfg);
                else {
                    auto d = firstDefaults;
                    d.dropDownList = cfg;
                    control->SetDefaults(d);
                }
                auto borderIs = [&](int x, xx::RGBA8 color) {
                    return background.s9.borderFrame.uvRect.x == x && background.s9.borderColor == color;
                };
                control->selected = control->focused = false;
                control->SetEnabledRecursive(true);
                control->FillTransRecursive();
                auto passes = childBrightnessIs(control, .8f) && borderIs(71, 0xFF0000_rgb);
                control->selected = control->focused = true;
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, 1.25f) && borderIs(72, 0x00FF00_rgb);
                control->SetEnabledRecursive(false);
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, .3f)
                    && background.s9.frame.uvRect.x == 61 && borderIs(73, 0x0000FF_rgb);
                control->SetEnabledRecursive(true);
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, 1.25f) && borderIs(72, 0x00FF00_rgb);
                control->selected = control->focused = false;
                control->FillTransRecursive();
                passes = passes && childBrightnessIs(control, .8f) && borderIs(71, 0xFF0000_rgb);
                background.s9.borderFrame.Clear();
                background.s9.borderColor = 0xFFFFFF_rgb;
                control->FillTransRecursive();
                check(passes && !background.s9.borderFrame && !background.s9.borderCacheValid
                    && background.s9.borderColor == 0xFFFFFF_rgb,
                    std::format("{} applies each state brightness and border and clears removed borders", name));
            };
            checkControlStates(labelButton.pointer, firstDefaults.labelButton, labelButton->RefBackground(), "LabelButton");
            checkControlStates(dropdown.pointer, firstDefaults.dropDownList, dropdown->RefBackground(), "DropDownList");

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
            checkCopiedStates(styledSlider.pointer, firstDefaults.slider, "Slider");
            styledSlider->SetEnabledRecursive(false);
            styledSlider->FillTransRecursive();
            styledSlider->SetValue(.4).FillTransRecursive();
            check(childBrightnessIs(styledSlider.pointer, .3f)
                && styledSlider->RefFill().size.x == 40 && styledSlider->RefCaption().txt.bmf == firstDefaults.slider.font,
                "updating a disabled slider value preserves its font and disabled brightness");
            styledSlider->SetEnabledRecursive(true);
            styledSlider->FillTransRecursive();

            {
                auto local = firstDefaults;
                local.dropDownList.font = stateFont;
                local.dropDownList.onStateChanged = [](xx::DropDownList& list, xx::UIState state) {
                    list.SetColorplus(state == xx::UIState::Disabled ? .3f : state == xx::UIState::Highlight ? 1.25f : .8f);
                    list.SetPopupColor(state == xx::UIState::Disabled ? 0x0000FF_rgb : 0xFFFFFF_rgb);
                };
                local.dropDownListItem.onStateChanged = [](xx::DropDownListItem& row, xx::UIState state) {
                    auto cfg = row.owner->itemDefaults;
                    if (state == xx::UIState::Disabled) {
                        cfg.font = row.owner->RefSelectedText().txt.bmf;
                        cfg.textColor = 0xFF0000_rgb;
                    }
                    cfg.colorplus = state == xx::UIState::Disabled ? .2f : state == xx::UIState::Highlight ? 1.4f : .7f;
                    row.SetAppearance(cfg);
                };
                dropdown->selected = dropdown->focused = false;
                dropdown->SetDefaults(local).FillTransRecursive();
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
                    && stateItem->RefText().txt.bmf == stateFont
                    && stateItem->RefText().txt.color == 0xFF0000_rgb
                    && dropdown->RefPopupBackground().s9.color == 0x0000FF_rgb
                    && closeBrightness(dropdown->RefPopupBackground().s9.colorplus, 0.3f);
                dropdown->SetEnabledRecursive(true);
                dropdown->FillTransRecursive();
                check(popupBrightness && childBrightnessIs(stateItem, 1.4f)
                    && stateItem->RefText().txt.bmf == local.dropDownListItem.font
                    && dropdown->RefPopupBackground().s9.color == 0xFFFFFF_rgb
                    && closeBrightness(dropdown->RefPopupBackground().s9.colorplus, 1.25f),
                    "open dropdown popup and highlighted item switch to dark and restore after re-enabling");
                dropdown->RefPopupDismissArea().RequestDismiss();
                dropdown->SetEnabledRecursive(false);
                dropdown->FillTransRecursive();
                dropdown->PopList();
                check(!dropdown->IsOpen() && childBrightnessIs(dropdown.pointer, .3f),
                    "a disabled dropdown retains its disabled appearance and refuses to open");
                dropdown->SetEnabledRecursive(true);
                dropdown->FillTransRecursive();
                xx::Weak<xx::DropDownList> weakDropdown = dropdown;
                dropdown->onPopClosed = [&] {
                    dropdown->SwapRemove();
                    dropdown.Reset();
                };
                dropdown->PopList();
                dropdown->RefPopupDismissArea().RequestDismiss();
                check(!weakDropdown, "DropDownList onPopClosed can remove and destroy its owner");
            }
            game.worldMinXY = savedMin;
            game.worldMaxXY = savedMax;

            labelButton->RefText().SetEnabledRecursive(false);
            labelButton->RefBackground().SetEnabledRecursive(false);
            labelButton->RefBackground().FillTrans();
            auto ownerBrightness = childBrightnessIs(labelButton.pointer, .8f);
            labelButton->selected = true;
            labelButton->FillTransRecursive();
            ownerBrightness = ownerBrightness
                && childBrightnessIs(labelButton.pointer, 1.25f);
            labelButton->SetEnabledRecursive(false);
            labelButton->FillTransRecursive();
            ownerBrightness = ownerBrightness
                && childBrightnessIs(labelButton.pointer, .3f);
            labelButton->selected = false;
            labelButton->SetEnabledRecursive(true);
            labelButton->FillTransRecursive();
            check(ownerBrightness
                && childBrightnessIs(labelButton.pointer, .8f),
                "drawing children use their control's brightness regardless of their own enabled state");

            xx::List<xx::ZNode> refreshedControlNodes;
            labelButton->enabled = false;
            labelButton->FillTransRecursive();
            xx::FillZNodes(refreshedControlNodes, labelButton.pointer);
            auto explicitStateApplied = !refreshedControlNodes.Empty()
                && labelButton->RefBackground().s9.frame.uvRect.x == 61
                && closeBrightness(labelButton->RefBackground().s9.colorplus, .3f);
            for (int pass = 0; pass < 2; ++pass) {
                refreshedControlNodes.Clear();
                labelButton->FillTransRecursive();
                xx::FillZNodes(refreshedControlNodes, labelButton.pointer);
                explicitStateApplied = explicitStateApplied
                    && childBrightnessIs(labelButton.pointer, .3f);
            }
            refreshedControlNodes.Clear();
            labelButton->enabled = true;
            labelButton->FillTransRecursive();
            xx::FillZNodes(refreshedControlNodes, labelButton.pointer);
            check(explicitStateApplied && !refreshedControlNodes.Empty()
                && labelButton->RefBackground().s9.frame.uvRect.x == firstDefaults.labelButton.background.frame.uvRect.x
                && closeBrightness(labelButton->RefBackground().s9.colorplus, .8f),
                "FillTransRecursive applies enabled changes before collecting drawing nodes");

            {
                auto drawingDefaults = makeConfigDefaults(1, 0xFFFFFF_rgb);
                auto texture = xx::MakeShared<xx::GLTexture>();
                auto drawingAppearance = makeAppearance(1, 0xFFFFFF_rgb);
                drawingAppearance.frame.tex = texture;
                auto font = makeFont();
                font->charArray['A'].texId = texture.pointer;
                drawingDefaults.font = font;
                auto drawingLabel = configRoot->Make<xx::Label>();
                drawingLabel->Init(1, 0, 0, 20, 0xFFFFFF_rgb, 0.6f, font).SetText("A");
                auto drawingImage = configRoot->Make<xx::Image>();
                xx::Frame drawingFrame{ texture, 0, 0, 16, 16 };
                drawingImage->Init(1, 0, 0, drawingFrame, 0, true, xx::ImageRadians::Zero, 0xFFFFFF_rgb, 0.8f);
                auto drawingScale9 = configRoot->Make<xx::Scale9>();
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
                check(drawBrightnessIs(drawingLabel.pointer, 0.6f)
                    && drawBrightnessIs(drawingImage.pointer, 0.8f)
                    && drawBrightnessIs(drawingScale9.pointer, 1.2f),
                    "Enabled flags preserve caller-assigned drawing brightness");

                drawingLabel->txt.colorplus = 0.17f;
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
                for (auto turn : { xx::ImageRadians::PiDiv2, xx::ImageRadians::NegPiDiv2 }) {
                    auto image = cacheRoot->Make<xx::Image>();
                    xx::Frame wide{ texture, 0, 0, 40, 20 };
                    auto angle = turn == xx::ImageRadians::PiDiv2 ? 1.5707963f : -1.5707963f;
                    auto submittedImageIs = [&](xx::XY center, xx::XY scale) {
                        if (!drawBrightnessIs(image.pointer, 1.f)) return false;
                        auto const& q = quad.data[0];
                        return q.pos == center && q.anchor == xx::XY{ .5f, .5f }
                            && q.scale == scale && closeBrightness(q.radians, angle);
                    };
                    // Local origin (7, 8) maps to (19, 30). World scale (4, 3) acts
                    // on the rotated box, so the source quad starts with scale (3, 4).
                    image->Init(1, { 7, 8 }, 0, wide, 0, true, turn, 0xFFFFFF_rgb, 1.f, { 2, 1 });
                    check(image->size == xx::XY{ 20, 40 } && submittedImageIs({ 59, 90 }, { 3, 4 }),
                        "quarter turns swap natural Image dimensions and rotate about the box center");

                    image->Init(1, { 7, 8 }, 0, wide, { 100, 80 }, true, turn);
                    check(image->scale == xx::XY{ 2, 1 } && image->size == xx::XY{ 100, 80 }
                        && submittedImageIs({ 219, 150 }, { 6, 8 }),
                        "Image re-init preserves explicit scale and centers aspect-fit content in the rotated box");
                    image->Init(1, { 7, 8 }, 0, wide, { 100, 80 }, false, turn);
                    check(submittedImageIs({ 219, 150 }, { 6, 20 }),
                        "Image stretch fills both axes of the rotated box");
                    image->SetFrame(xx::Frame{ texture, 0, 0, 20, 10 });
                    check(!image->keepAspect && submittedImageIs({ 219, 150 }, { 12, 40 }),
                        "Image SetFrame immediately refits the replacement frame using stretch");
                    image->size = { 60, 100 };
                    image->FillTrans();
                    check(!image->keepAspect && submittedImageIs({ 139, 180 }, { 15, 24 }),
                        "Image FillTrans preserves stretch after a layout resize");
                    image->RebuildScale(true);
                    image->FillTrans();
                    check(image->keepAspect && submittedImageIs({ 139, 180 }, { 15, 20 }),
                        "legacy Image RebuildScale(bool) persists the fit policy");

                    auto submittedAlphaIs = [&](float alpha, int expected) {
                        image->alpha = alpha;
                        return drawBrightnessIs(image.pointer, 1.f) && quad.data[0].color.a == expected;
                    };
                    check(submittedAlphaIs(-1.f, 0) && submittedAlphaIs(.5f, 128) && submittedAlphaIs(2.f, 255),
                        "Image clamps and rounds submitted alpha");
                }

                auto cachedPanel = cacheRoot->Make<xx::Scale9>();
                cachedPanel->Init(1, { 7, 8 }, 0, { 120, 130 }, drawingAppearance.frame,
                    drawingAppearance.center, 1, 0xFFFFFF_rgb);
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
                cachedPanel->s9.color = 0x0000FF_rgb;
                cachedPanel->alpha = 0.5f;
                cachedPanel->s9.texScale = { 4, 5 };
                auto explicitCacheRefresh = submittedPanelIs({ 19, 30 }, { 240, 390 }, { 2, 3 }, 0xFFFFFF_rgb)
                    && cachedPanel->s9.color == 0x0000FF_rgb
                    && cachedPanel->s9.texScale == xx::XY{ 4, 5 };
                cachedPanel->FillTrans();
                explicitCacheRefresh = explicitCacheRefresh
                    && submittedPanelIs({ 19, 30 }, { 240, 390 }, { 8, 15 }, WithAlpha(0x0000FF_rgb, 127))
                    && cachedPanel->s9.color == 0x0000FF_rgb
                    && cachedPanel->s9.texScale == xx::XY{ 4, 5 }
                    && cachedPanel->s9.pos == xx::XY{ 19, 30 }
                    && cachedPanel->s9.size == xx::XY{ 120, 130 }
                    && cachedPanel->s9.scale == xx::XY{ 2, 3 };
                cacheRoot->position = { 10, 20 };
                cacheRoot->scale = { 3, 4 };
                cacheRoot->FillTransRecursive();
                check(explicitCacheRefresh
                    && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 12, 20 }, WithAlpha(0x0000FF_rgb, 127))
                    && cachedPanel->s9.pos == xx::XY{ 31, 52 }
                    && cachedPanel->s9.size == xx::XY{ 120, 130 }
                    && cachedPanel->s9.scale == xx::XY{ 3, 4 }
                    && cachedPanel->s9.texScale == xx::XY{ 4, 5 }
                    && cachedPanel->s9.color == 0x0000FF_rgb,
                    "Scale9 caches change through FillTrans and inherit parent changes through FillTransRecursive");

                auto stableDrawingInputs = true;
                for (int pass = 0; pass < 3; ++pass) {
                    cachedPanel->FillTrans();
                    stableDrawingInputs = stableDrawingInputs
                        && cachedPanel->s9.color == 0x0000FF_rgb
                        && cachedPanel->s9.texScale == xx::XY{ 4, 5 }
                        && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 12, 20 }, WithAlpha(0x0000FF_rgb, 127));
                }
                check(stableDrawingInputs,
                    "repeated Scale9 refreshes preserve local appearance and apply scale and alpha exactly once");

                auto changedFrame = drawingAppearance.frame;
                changedFrame.uvRect.x = 13;
                changedFrame.uvRect.y = 17;
                cachedPanel->Set(changedFrame, { 1, 2, 6, 5 }, { 2, 3 }, WithAlpha(0x0A141E_rgb, 160), 0.65f);
                auto changedAppearanceCopied = cachedPanel->s9.frame.uvRect.x == 13
                    && cachedPanel->s9.frame.uvRect.y == 17
                    && cachedPanel->s9.center.x == 1 && cachedPanel->s9.center.y == 2
                    && cachedPanel->s9.center.w == 6 && cachedPanel->s9.center.h == 5
                    && cachedPanel->s9.color == WithAlpha(0x0A141E_rgb, 160)
                    && cachedPanel->s9.texScale == xx::XY{ 2, 3 }
                    && closeBrightness(cachedPanel->s9.colorplus, 0.65f);
                check(changedAppearanceCopied
                    && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 12, 20 }, WithAlpha(0x0000FF_rgb, 127))
                    && quad.data[4].texRect.x == 2 && quad.data[4].texRect.y == 2
                    && quad.data[4].texRect.w == 2 && quad.data[4].texRect.h == 2,
                    "Set changes local inputs while preserving submitted drawing data until FillTrans");
                cachedPanel->FillTrans();
                auto changedAppearanceApplied = changedAppearanceCopied
                    && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 6, 12 }, WithAlpha(0x0A141E_rgb, 80), 0.65f)
                    && quad.data[4].texRect.x == 14 && quad.data[4].texRect.y == 19
                    && quad.data[4].texRect.w == 6 && quad.data[4].texRect.h == 5;
                for (int pass = 0; pass < 3; ++pass) {
                    cachedPanel->FillTrans();
                    changedAppearanceApplied = changedAppearanceApplied
                        && cachedPanel->s9.color == WithAlpha(0x0A141E_rgb, 160)
                        && cachedPanel->s9.texScale == xx::XY{ 2, 3 }
                        && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 6, 12 }, WithAlpha(0x0A141E_rgb, 80), 0.65f);
                }
                cachedPanel->alpha = 1.f;
                cachedPanel->FillTrans();
                check(changedAppearanceApplied
                    && submittedPanelIs({ 31, 52 }, { 360, 520 }, { 6, 12 }, WithAlpha(0x0A141E_rgb, 160), 0.65f),
                    "FillTrans applies Set inputs and preserves source alpha across refreshes and opacity restoration");

                cachedPanel->Set(changedFrame, { 1, 2, 6, 5 }, { 2, 3 }, WithAlpha(0x0A141E_rgb, 160));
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
                    appearance.color = WithAlpha(0x0B1621_rgb, 160);
                    auto borderedPanel = cacheRoot->Make<xx::Scale9>();
                    borderedPanel->Init(1, { 10, 20 }, 0, { 100, 80 }, appearance.frame,
                        appearance.center, appearance.textureScale, appearance.color, .7f);
                    borderedPanel->alpha = .5f;
                    borderedPanel->FillTrans();
                    check(!borderedPanel->s9.borderFrame && !borderedPanel->s9.borderCacheValid
                        && backgroundMatchesS9(borderedPanel.pointer, appearance, .7f, 9),
                        "Scale9 defaults to an empty border and submits the original S9 geometry colors and quad count");

                    xx::Frame borderFrame{ texture, 32, 40, 48, 48 };
                    constexpr xx::RGBA8 borderColor = WithAlpha(0xD27850_rgb, 100);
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

                    auto& inputCfg = drawingDefaults.textInput;
                    inputCfg.background = appearance;
                    inputCfg.font = font;
                    inputCfg.colorplus = .7f;
                    inputCfg.onStateChanged = nullptr;
                    auto drawingInput = cacheRoot->Make<xx::TextInput>();
                    drawingInput->Init(1, { 10, 20 }, 0, { 240, 48 }, 20, inputCfg);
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
                    game.uiColorPickerFrames = { drawingFrame, drawingFrame, drawingFrame, drawingFrame,
                        xx::Frame{ texture, 37, 13, 65, 64 } };
                    auto& pickerCfg = drawingDefaults.colorPicker;
                    pickerCfg.background = appearance;
                    pickerCfg.font = font;
                    pickerCfg.colorplus = 1.f;
                    pickerCfg.onStateChanged = nullptr;
                    auto drawingPicker = cacheRoot->Make<xx::ColorPicker>();
                    drawingPicker->previewWidth = 0;
                    drawingPicker->showHexText = false;
                    drawingPicker->borderThickness = 0;
                    drawingPicker->Init(1, { 10, 20 }, 0, { 240, 160 }, 0xFFFFFF_rgb, false, pickerCfg);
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
                    auto checkEmbeddedBorder = [&](auto* control, auto const& plain, int contentQuads, std::string_view name) {
                        auto cfg = plain;
                        cfg.onStateChanged = [](auto& target, xx::UIState state) {
                            auto& s9 = target.RefBackground().s9;
                            if (state == xx::UIState::Disabled) {
                                s9.borderFrame.Clear();
                                return;
                            }
                            auto highlight = state == xx::UIState::Highlight;
                            s9.borderFrame = xx::Frame(s9.frame.tex, highlight ? 40 : 32, 40, 48, 48);
                            s9.borderColor = highlight ? WithAlpha(0x3296C8_rgb, 120) : WithAlpha(0xD27850_rgb, 100);
                        };
                        control->SetDefaults(cfg).Commit();
                        cfg.onStateChanged = nullptr;
                        cfg.background = {};
                        auto passed = true;
                        for (int state : { 0, 1, 2, 0 }) {
                            control->selected = state != 0;
                            control->enabled = state != 2;
                            auto expected = state == 2 ? appearance : borderAppearance;
                            if (state == 1) {
                                expected.borderFrame.uvRect.x += 8;
                                expected.borderColor = WithAlpha(0x3296C8_rgb, 120);
                            }
                            for (float opacity : { .5f, 0.f, 1.f }) {
                                control->alpha = opacity;
                                for (int pass = 0; pass < 3; ++pass) {
                                    control->FillTrans();
                                    passed = passed && backgroundMatchesS9B(control, expected, plain.colorplus,
                                        (expected.borderFrame ? 18 : 9) + contentQuads);
                                }
                            }
                        }
                        check(passed, std::format("{} copies its state callback and preserves border geometry, layer order and alpha", name));
                        control->SetDefaults(plain).Commit();
                    };
                    checkEmbeddedBorder(drawingInput.pointer, inputCfg, 0, "TextInput");
                    checkEmbeddedBorder(drawingPicker.pointer, pickerCfg, 14, "ColorPicker");
                    check(backgroundMatchesS9(drawingInput.pointer, appearance, .7f, 9)
                        && backgroundMatchesS9(drawingPicker.pointer, appearance, 1.f, 23),
                        "applying borderless defaults removes embedded TextInput and ColorPicker borders and cached border quads");

                    drawingPicker->paddings = { 12, 12, 12, 12 };
                    drawingPicker->alphaEnabled = true;
                    drawingPicker->previewWidth = 76;
                    drawingPicker->alpha = .5f;
                    drawingPicker->checkerColor0 = WithAlpha(0x70B4FA_rgb, 160);
                    drawingPicker->checkerColor1 = WithAlpha(0x8C6032_rgb, 100);
                    drawingPicker->FillTrans();
                    captureNode(drawingPicker.pointer);
                    auto checkerPair = [&](int i, xx::XY pos, xx::XY cell, uint16_t cols, uint16_t rows, int first) {
                        xx::RGBA8 colors[]{ drawingPicker->checkerColor0, drawingPicker->checkerColor1 };
                        for (int j = 0; j < 2; ++j) {
                            xx::Shader_QuadData expected;
                            expected.Fill({ uint16_t(37 + j), 13, cols, rows },
                                drawingPicker->worldMinXY + pos * drawingPicker->worldScale, 0,
                                cell * drawingPicker->worldScale, 0, 1.f, xx::Premultiply(colors[first ^ j], .5f));
                            if (!sameQuad(quad.data[i + j], expected)) return false;
                        }
                        return true;
                    };
                    // Nine background quads and four ramps precede the 216x18 bar and 76x84 preview.
                    check(quad.count == 39 && quad.lastTexture == texture.pointer
                        && checkerPair(13, { 12, 12 }, { 8, 8 }, 27, 2, 1)
                        && checkerPair(15, { 12, 28 }, { 8, 2 }, 27, 1, 0)
                        && checkerPair(18, { 152, 64 }, { 8, 8 }, 9, 10, 1)
                        && checkerPair(20, { 224, 64 }, { 4, 8 }, 1, 10, 0)
                        && checkerPair(22, { 152, 144 }, { 8, 4 }, 9, 1, 0)
                        && checkerPair(24, { 224, 144 }, { 4, 4 }, 1, 1, 1),
                        "ColorPicker batches atlas checker masks and keeps alternating translucent colors at cropped edges");
                    game.uiColorPickerFrames.checker.Clear();
                    captureNode(drawingPicker.pointer);
                    check(quad.count == 9 + 4 + 27 * 3 + 1 + 10 * 11 + 1 + 12
                        && quad.data[13].color == xx::Premultiply(drawingPicker->checkerColor0, .5f)
                        && quad.data[14].color == xx::Premultiply(drawingPicker->checkerColor1, .5f),
                        "ColorPicker falls back to individual cells after the atlas mask is cleared");
                    game.uiColorPickerFrames = std::move(previousPickerFrames);
                }

                auto brightnessLayoutTarget = configRoot->Make<xx::Node>();
                xx::Layouter brightnessLayout;
                brightnessLayout.SetFont(font).InitBegin(brightnessLayoutTarget, 1, 0, 0, 200)
                    .Text("A", 20).Image(drawingFrame, { 16, 16 }).InitEnd();
                auto& layoutLabel = brightnessLayoutTarget->At<xx::Label>(0);
                auto& layoutImage = brightnessLayoutTarget->At<xx::Image>(1);
                auto layoutBrightness = drawBrightnessIs(&layoutLabel, 1.f)
                    && drawBrightnessIs(&layoutImage, 1.f);
                brightnessLayoutTarget->SetEnabledRecursive(false);
                layoutBrightness = layoutBrightness && drawBrightnessIs(&layoutLabel, 1.f)
                    && drawBrightnessIs(&layoutImage, 1.f);
                auto darkLayoutTarget = configRoot->Make<xx::Node>();
                darkLayoutTarget->enabled = false;
                xx::Layouter darkLayout;
                darkLayout.SetFont(font).InitBegin(darkLayoutTarget, 1, 0, 0, 200)
                    .Text("A", 20).Image(drawingFrame, { 16, 16 }).InitEnd();
                check(layoutBrightness
                    && drawBrightnessIs(&darkLayoutTarget->At<xx::Label>(0), 1.f)
                    && drawBrightnessIs(&darkLayoutTarget->At<xx::Image>(1), 1.f),
                    "Layouter drawing children keep their own brightness regardless of the target enabled state");
                quad.count = previousCount;
                quad.lastTexture = previousTexture;
                game.shader = previousShader;
            }
            game.uiAutoUpdates.Clear();
        }
        {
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
            auto previousFont = game.uiDefaults.font;
            game.uiDefaults.font = makeLinkFont(40);
            xx::LinkDefaults linkDefaults;
            linkDefaults.font = makeLinkFont(20);
            linkDefaults.onStateChanged = [](xx::Link& control, xx::UIState state) {
                auto& text = control.RefText();
                if (state == xx::UIState::Highlight) {
                    text.txt.color = 0xFFFF00_rgb;
                    text.txt.colorplus = 1.25f;
                }
                else if (state == xx::UIState::Disabled) {
                    text.txt.color = 0x505050_rgb;
                    text.txt.colorplus = .25f;
                }
                else {
                    text.txt.color = 0x0000FF_rgb;
                    text.txt.colorplus = .75f;
                }
            };
            auto linkRoot = xx::MakeShared<xx::Node>();
            linkRoot->InitRoot(1);
            auto link = linkRoot->Make<LayoutProbe<xx::Link>>();
            link->Init(50, { -1200, -1000 }, 0, 20, "AA", linkDefaults);
            auto& label = link->RefText();
            check(link->layoutCalls == 1 && label.txt.chars.len == 2 && link->worldSize == label.worldSize
                && link->indexAtUiGrid != -1 && link->PosInArea(link->worldMaxXY - 1),
                "Link Init measures its text and registers the full hit area in one layout");
            auto appearanceIs = [&](xx::RGBA8 color, float brightness) {
                return label.txt.color == color && label.txt.colorplus == brightness;
            };
            check(link->children.len == 1 && link->children[0]->typeId == xx::Label::cTypeId
                && link->IsBaseOf<xx::ButtonBase>() && !link->IsBaseOf<xx::Button>() && link->size == xx::XY{ 20, 20 }
                && label.position == xx::XY{} && label.anchor == xx::XY{} && appearanceIs(0x0000FF_rgb, .75f),
                "Link creates only a Label and its clickable bounds match the text");
            check(label.txt.bmf == linkDefaults.font && label.txt.bmf != game.uiDefaults.font,
                "Link uses the explicit preset font ahead of the game default");
            {
                auto fallback = linkRoot->Make<xx::Link>();
                fallback->Init(50, { -1200, -1300 }, 0, 20, U"AA", {});
                auto resolved = game.uiDefaults.font;
                game.uiDefaults.font = previousFont;
                fallback->FillTransRecursive();
                check(fallback->RefText().txt.bmf == resolved && fallback->size == xx::XY{ 10, 20 },
                    "Link resolves a missing preset font once and retains it after the default changes");
                fallback->SwapRemove();
            }
            link->SetTextFTR("AAAA");
            check(link->size == xx::XY{ 40, 20 }
                && link->PosInArea(link->trans()({ 39, 12 })),
                "Link SetTextFTR expands both layout and clickable bounds for longer text");
            link->selected = true;
            link->FillTransRecursive();
            check(appearanceIs(0xFFFF00_rgb, 1.25f), "selected Link highlights its text color and brightness");
            link->selected = false;
            link->FillTransRecursive();
            game.uiHandler.Reset();
            for (auto& button : game.mouse) button.Release();
            game.mousePos = link->trans()(link->size * 0.5f);
            check(link->OnMouseMove() == 1 && link->focused && owns(link.pointer)
                && appearanceIs(0xFFFF00_rgb, 1.25f),
                "hover focuses Link and applies the highlighted text appearance");
            int clicks{};
            link->onClicked = [&] { ++clicks; };
            link->selected = true;
            link->enabled = false;
            link->FillTransRecursive();
            check(appearanceIs(0x505050_rgb, .25f) && link->OnMouseMove() == 0
                && link->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT) == 0 && clicks == 0,
                "disabled Link uses dark text despite selection and focus and rejects interaction");
            link->enabled = true;
            link->selected = false;
            link->FillTransRecursive();
            check(link->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT) == 1 && clicks == 1
                && !link->focused && !game.uiHandler && appearanceIs(0x0000FF_rgb, .75f),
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
                    "clicking Link keeps ButtonBase's existing focus cleanup and unregisters its update");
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
                other->Init(50, { -1200, -1080 }, 0, 20, "AA", linkDefaults);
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
                    selfRemovingLink->Init(70, 0, 0, 20, "AA", linkDefaults);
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
                    check(hoveredHand && weakLink && !aliveAfterRemoval, "clipped Link waits for release before invoking its callback");
                    game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
                    check(aliveAfterRemoval && !weakLink,
                        "a self-removing clipped Link survives its release callback and is destroyed before Update");
                    game.BaseUpdate();
                    check(game.uiCursor.tex == arrowTexture, "removing the clipped Link restores the default arrow");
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
            auto underlined = linkDefaults;
            underlined.onStateChanged = [](xx::Link& control, xx::UIState state) {
                bool highlight = state == xx::UIState::Highlight;
                control.underlineThickness = highlight ? 1.5f : 0.f;
                control.underlineOffset = 2.5f;
                control.RefText().txt.color = highlight ? WithAlpha(0x1464F0_rgb, 160) : 0x0000FF_rgb;
                control.SetColorplus(highlight ? 1.25f : .75f);
            };
            link->SetDefaults(underlined).Commit();
            check(captureUnderline().empty(), "normal Link leaves the text without an underline");

            linkDefaults.font->charArray['A'].yoffset = 3;
            auto& secondGlyph = linkDefaults.font->charArray['B'];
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
                && underline[0].color == WithAlpha(0x1464F0_rgb, 80)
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
            link->underlineThickness = 0;
            check(captureUnderline().empty(), "highlight underline can be disabled by setting its thickness to zero");
            link->underlineThickness = 1.5f;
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
        }
        bmtext_smoke::Run(game, check);
        dropdownlist_smoke::Run(game, check);
        logview_smoke::Run(game, check);
        textinput_smoke::Run(game, check);
        window_smoke::Run(game, check);
        taskbar_smoke::Run(game, check);
        hover_cache_smoke::Run(game, check);
        layout_update_smoke::Run(game, check);
        game.uiDefaults = std::move(originalDefaults);
        std::println(std::cout, "UI input smoke: {} checks, {} failures", checks, failures);
        return failures ? 1 : 0;
    }
}
