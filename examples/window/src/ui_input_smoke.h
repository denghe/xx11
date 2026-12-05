#pragma once

namespace ui_input_smoke {

    struct RecordingSkin : xx::Skin {
        xx::InteractionNode* lastFocus{};
        xx::InteractionNode* lastUpdate{};
        int focusCalls{}, updateCalls{};
        bool updatedFocused{};

        void OnFocus(xx::InteractionNode* node) override {
            lastFocus = node;
            ++focusCalls;
        }

        void Record(xx::InteractionNode* node) {
            lastUpdate = node;
            updatedFocused = node->focused;
            ++updateCalls;
        }
    };

    struct InputSkin : RecordingSkin {
        using xx::Skin::SkinUpdate;
        void SkinUpdate(xx::Button* node) override { Record(node); }
        void SkinUpdate(xx::Slider* node) override { Record(node); }
    };

    struct RoutingSkin : RecordingSkin {
        using xx::Skin::SkinUpdate;
        int controlType{};

        void SkinUpdate(xx::LabelButton* node) override { controlType = 1; Record(node); }
        void SkinUpdate(xx::ImageButton* node) override { controlType = 2; Record(node); }
        void SkinUpdate(xx::ImageLabelButton* node) override { controlType = 3; Record(node); }
        void SkinUpdate(xx::CheckBox* node) override { controlType = 4; Record(node); }
        void SkinUpdate(xx::DropDownList* node) override { controlType = 5; Record(node); }
        void SkinUpdate(xx::Slider* node) override { controlType = 6; Record(node); }
    };

    struct DerivedLabelButton : xx::LabelButton {
        static constexpr uint32_t cTypeId{ 0x00111111 };
    };

    inline int Run(xx::GameBase& game) {
        auto originalSkin = game.defaultSkin;
        auto skin = xx::MakeShared<InputSkin>();
        game.defaultSkin = skin;
        game.uiGrid.Init(64, 128);
        for (auto& button : game.mouse) button.globalTime = &game.time;
        auto root = xx::MakeShared<xx::Node>();
        root->InitRoot(1);
        auto makeButton = [&](int z, float y) {
            auto button = root->Make<xx::Button>();
            button->InitDerived<xx::Button>(z, { 0, y }, { 0.5f, 0.5f }, 1, { 200, 88 });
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
        };

        low->SetFocus();
        check(skin->lastFocus == low.pointer && skin->focusCalls == 1
            && skin->lastUpdate == low.pointer && skin->updateCalls == 1 && skin->updatedFocused,
            "focus uses the default skin's sound and Button styling hooks");
        low->LostFocus();
        check(skin->lastUpdate == low.pointer && skin->updateCalls == 2 && !skin->updatedFocused
            && skin->focusCalls == 1 && !game.uiHandler,
            "lost focus updates the default skin after clearing focus");

        auto replacementSkin = xx::MakeShared<InputSkin>();
        game.defaultSkin = replacementSkin;
        low->SetFocus();
        low->LostFocus();
        check(replacementSkin->lastFocus == low.pointer && replacementSkin->focusCalls == 1
            && replacementSkin->lastUpdate == low.pointer && replacementSkin->updateCalls == 2
            && !replacementSkin->updatedFocused && skin->updateCalls == 2,
            "replacing the default skin redirects existing controls' focus hooks");

        auto routingSkin = xx::MakeShared<RoutingSkin>();
        game.defaultSkin = routingSkin;
        auto checkRouting = [&]<typename T>(std::string_view name, int expectedType) {
            auto control = xx::MakeShared<T>();
            control->typeId = T::cTypeId;
            auto before = routingSkin->updateCalls;
            game.defaultSkin->SkinUpdate(static_cast<xx::InteractionNode*>(control.pointer));
            check(routingSkin->lastUpdate == control.pointer && routingSkin->controlType == expectedType
                && routingSkin->updateCalls == before + 1,
                std::format("InteractionNode pointer selects {} skin overload", name));
            if constexpr (std::is_base_of_v<xx::Button, T>) {
                before = routingSkin->updateCalls;
                game.defaultSkin->SkinUpdate(static_cast<xx::Button*>(control.pointer));
                check(routingSkin->lastUpdate == control.pointer && routingSkin->controlType == expectedType
                    && routingSkin->updateCalls == before + 1,
                    std::format("Button pointer selects {} skin overload", name));
            }
            before = routingSkin->updateCalls;
            game.defaultSkin->SkinUpdate(control.pointer);
            check(routingSkin->lastUpdate == control.pointer && routingSkin->controlType == expectedType
                && routingSkin->updateCalls == before + 1,
                std::format("concrete pointer selects {} skin overload", name));
            before = routingSkin->updateCalls;
            auto focusBefore = routingSkin->focusCalls;
            control->SetFocus();
            check(routingSkin->lastFocus == control.pointer && routingSkin->focusCalls == focusBefore + 1
                && routingSkin->controlType == expectedType && routingSkin->lastUpdate == control.pointer
                && routingSkin->updateCalls == before + 1 && routingSkin->updatedFocused,
                std::format("{} focus reaches its skin overload", name));
            control->LostFocus();
            check(routingSkin->controlType == expectedType && routingSkin->lastUpdate == control.pointer
                && routingSkin->updateCalls == before + 2 && !routingSkin->updatedFocused
                && routingSkin->focusCalls == focusBefore + 1 && !game.uiHandler,
                std::format("{} lost focus reaches its skin overload", name));
        };
        checkRouting.operator()<xx::LabelButton>("LabelButton", 1);
        checkRouting.operator()<xx::ImageButton>("ImageButton", 2);
        checkRouting.operator()<xx::ImageLabelButton>("ImageLabelButton", 3);
        checkRouting.operator()<xx::CheckBox>("CheckBox", 4);
        checkRouting.operator()<xx::DropDownList>("DropDownList", 5);
        checkRouting.operator()<xx::Slider>("Slider", 6);
        checkRouting.operator()<DerivedLabelButton>("derived LabelButton", 1);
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
            check(owns(low) && !middle->focused, "held mouse button prevents hover takeover");
            game.mouse[button].Release();
            game.HandleMouseMove({ 0, 30 });
            check(owns(middle) && !low->focused, "hover takeover resumes after mouse release");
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
            auto originalFont = game.defaultSkin->font;
            game.defaultSkin->font.Emplace();
            game.defaultSkin->font->charArray.fill({});
            game.defaultSkin->font->fontSize = game.defaultSkin->font->lineHeight = 32;
            auto makeConfigSkin = [font = game.defaultSkin->font](float textureScale, xx::RGBA8 backgroundColor) {
                auto result = xx::MakeShared<xx::Skin>();
                result->font = font;
                for (auto member : { &xx::Skin::cfg_s9, &xx::Skin::cfg_s9_button_normal, &xx::Skin::cfg_s9_button_highlight,
                    &xx::Skin::cfg_s9_panel_bg, &xx::Skin::cfg_slider_bar, &xx::Skin::cfg_s9_slider_block }) {
                    auto& cfg = result.pointer->*member;
                    cfg.frame.uvRect = { 0, 0, 16, 16 };
                    cfg.textureScale = textureScale;
                }
                result->cfg_s9_panel_bg.color = backgroundColor;
                result->cfg_s9_button_normal.color = xx::RGBA8_Red;
                result->cfg_s9_button_highlight.color = xx::RGBA8_Green;
                result->cfg_slider_bar.color = xx::RGBA8_Blue;
                result->cfg_s9_slider_block.color = xx::RGBA8_Yellow;
                return result;
            };
            auto firstSkin = makeConfigSkin(1, xx::RGBA8_Red);
            auto secondSkin = makeConfigSkin(2, xx::RGBA8_Blue);
            secondSkin->cfg_slider_bar.color = xx::RGBA8_Green;
            secondSkin->cfg_s9_slider_block.color = xx::RGBA8_Blue;
            game.defaultSkin = firstSkin;
            auto configRoot = xx::MakeShared<xx::Node>();
            configRoot->InitRoot(1);
            auto styledSlider = configRoot->Make<xx::Slider>();
            styledSlider->Init(1, 0, 0, 100, 20, 100, 20, 0);
            check(styledSlider->At<xx::Scale9>(1).size.x == 5,
                "slider starts with the current skin's minimum bar width");
            auto dropdown = configRoot->Make<xx::DropDownList>();
            xx::Frame icon;
            icon.uvRect = { 0, 0, 8, 8 };
            firstSkin->dropdownlist_icon = icon;
            firstSkin->dropdownlist_head = icon;
            secondSkin->dropdownlist_icon = icon;
            secondSkin->dropdownlist_head = icon;
            dropdown->InitBegin(1, 0, 0, { 200, 100 });
            dropdown->items.Emplace(U"item");
            dropdown->InitEnd();
            auto styledButton = configRoot->Make<xx::Button>();
            styledButton->Init(1, 0, 0, { 100, 80 });
            check(styledButton->At<xx::Scale9>(0).s9.color == xx::RGBA8_Red,
                "button uses the normal skin background");
            styledButton->selected = true;
            game.defaultSkin->SkinUpdate(styledButton.pointer);
            check(styledButton->At<xx::Scale9>(0).s9.color == xx::RGBA8_Green,
                "selected button uses the highlighted skin background");
            game.defaultSkin = secondSkin;
            secondSkin->cfg_s9_panel_bg = {};
            secondSkin->cfg_s9_panel_bg.color = xx::RGBA8_Yellow;
            secondSkin->cfg_s9_panel_bg.textureScale = 3;
            styledSlider->ApplyValue();
            check(styledSlider->At<xx::Scale9>(1).size.x == 9
                && styledSlider->At<xx::Scale9>(1).s9.color == xx::RGBA8_Green
                && styledSlider->At<xx::Scale9>(2).s9.color == xx::RGBA8_Blue,
                "existing slider uses the new skin's geometry and distinct bar and block styles");
            dropdown->PopList();
            check(dropdown->At<xx::Scale9>(3).s9.color == xx::RGBA8_Yellow
                && dropdown->At<xx::Scale9>(3).s9.texScale.x == 3,
                "dropdown popup uses the skin active when it opens");
            game.uiAutoUpdates.Clear();
            game.defaultSkin->font = std::move(originalFont);
        }
        game.defaultSkin = std::move(originalSkin);
        std::println(std::cout, "UI input smoke: {} checks, {} failures", checks, failures);
        return failures ? 1 : 0;
    }
}
