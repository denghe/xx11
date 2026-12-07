#pragma once

namespace textinput_smoke {

    struct Skin : xx::Skin {
        void OnFocus(xx::InteractionNode*) override {}
    };

    template<typename Check>
    void Run(xx::GameBase& game, Check&& check) {
        game.SetUIKeyboardHandler({});
        game.uiHandler.Reset();
        game.uiAutoUpdates.Clear();
        for (auto& state : game.keyboard) state.Release();
        for (auto& state : game.mouse) state.Release();
        auto previousSkin = game.defaultSkin;
        auto skin = xx::MakeShared<Skin>();
        auto font = xx::MakeShared<xx::BMFont>();
        font->charArray.fill({});
        font->fontSize = font->lineHeight = 24;
        skin->font = font;
        for (auto* cfg : { &skin->textInput.normal, &skin->textInput.highlight, &skin->textInput.dark }) {
            cfg->font = font;
            cfg->paddings = { 4, 8, 4, 8 };
        }
        game.defaultSkin = skin;
        auto root = xx::MakeShared<xx::Node>();
        root->InitRoot(1);
        root->position = { -1200, -1200 };
        root->FillTrans();
        auto make = [&](xx::Node& parent, xx::XY position) {
            auto field = parent.Make<xx::TextInput>();
            field->Init(50, position, 0, { 240, 48 }, 24);
            return field;
        };
        auto field = make(*root, { 0, 0 });
        auto other = make(*root, { 0, 80 });
        auto focused = [&](xx::TextInput* node) { return game.GetUIKeyboardHandler().pointer == node; };
        auto key = [&](int value, int modifiers = 0, int action = GLFW_PRESS) {
            game.HandleKey(value, action, modifiers);
        };
        int changed{}, submitted{};
        std::string submittedText;
        field->onChanged = [&](std::string const&) { ++changed; };
        field->onSubmit = [&](std::string const& value) { ++submitted; submittedText = value; };

        field->SetText(U"A\u4e2d\U0001f600B");
        check(field->GetText32() == U"A\u4e2d\U0001f600B" && field->GetText32().size() == 4
            && field->GetCaretPosition() == 4 && field->GetText() == "A\xe4\xb8\xad\xf0\x9f\x98\x80" "B"
            && changed == 0,
            "TextInput round-trips UTF-8 and UTF-32 and counts Unicode code points silently");
        field->SetTextEx("same").SetTextEx("same");
        check(changed == 1, "TextInput SetTextEx notifies once only when the value changes");
        field->SetText(std::string_view{ "A\xf0\x28\x8c\x28" "B\n\r\t\x7f" });
        check(field->GetText() == "A((B", "TextInput skips malformed UTF-8 and removes single-line control characters");
        field->SetText(std::u32string{ U'A', 0xd800, 0x110000, 0x2028, 0x2029, U'B' });
        check(field->GetText() == "AB", "TextInput rejects invalid Unicode scalars and Unicode line separators");

        field->SetText(U"A\u4e2d\U0001f600B").SetMaxLength(3);
        check(field->GetText32() == U"A\u4e2d\U0001f600" && field->GetCaretPosition() == 3 && changed == 1,
            "TextInput lowering maxLength truncates by code point without a change callback");
        field->SetFocus();
        check(focused(field) && field->focused && !other->focused,
            "TextInput obtains keyboard focus independently of mouse hover");
        game.HandleChar(U'X');
        check(field->GetText32() == U"A\u4e2d\U0001f600" && changed == 1,
            "TextInput refuses insertion at its Unicode length limit");
        field->SetSelection(1, 3);
        game.HandleChar(U'Z');
        check(field->GetText() == "AZ" && field->GetCaretPosition() == 2 && changed == 2,
            "TextInput replaces selection within the length limit and moves the caret after inserted text");
        game.HandleChar(U'\n');
        game.HandleChar(0xdfff);
        check(field->GetText() == "AZ" && changed == 2,
            "TextInput ignores invalid committed characters without firing changes");

        field->SetMaxLength(0).SetText(U"A\U0001f600B").SetCaretPosition(2);
        key(GLFW_KEY_BACKSPACE);
        check(field->GetText() == "AB" && field->GetCaretPosition() == 1,
            "TextInput Backspace removes an entire supplementary Unicode character");
        field->SetText("abcd");
        key(GLFW_KEY_LEFT, GLFW_MOD_SHIFT);
        key(GLFW_KEY_LEFT, GLFW_MOD_SHIFT);
        game.HandleChar(U'X');
        check(field->GetText() == "abX", "TextInput Shift+arrows extends selection for replacement");
        field->SetSelection(1, 3);
        key(GLFW_KEY_LEFT);
        check(field->GetCaretPosition() == 1, "TextInput Left collapses a selection to its start");
        key(GLFW_KEY_DELETE);
        check(field->GetText() == "aX" && field->GetCaretPosition() == 1,
            "TextInput Delete removes the next character without moving the caret");
        key(GLFW_KEY_HOME);
        game.HandleChar(U'0');
        key(GLFW_KEY_END);
        game.HandleChar(U'9');
        check(field->GetText() == "0aX9", "TextInput Home and End navigate to text boundaries");
        key(GLFW_KEY_A, GLFW_MOD_CONTROL);
        game.HandleChar(U'Q');
        check(field->GetText() == "Q", "TextInput Ctrl+A selects all for replacement");

        field->SetText("locked");
        field->readOnly = true;
        key(GLFW_KEY_A, GLFW_MOD_CONTROL);
        game.HandleChar(U'!');
        key(GLFW_KEY_BACKSPACE);
        key(GLFW_KEY_DELETE);
        key(GLFW_KEY_LEFT);
        check(field->GetText() == "locked" && field->GetCaretPosition() == 0,
            "TextInput readOnly blocks edits while preserving selection and caret navigation");
        field->readOnly = false;
        key(GLFW_KEY_ENTER);
        key(GLFW_KEY_ENTER, 0, GLFW_REPEAT);
        key(GLFW_KEY_ENTER, 0, GLFW_RELEASE);
        check(submitted == 1 && submittedText == "locked" && !game.keyboard[GLFW_KEY_ENTER],
            "TextInput Enter submits once on press and consumes the game key state");
        key(GLFW_KEY_ESCAPE);
        check(!focused(field) && !field->focused && !game.keyboard[GLFW_KEY_ESCAPE],
            "TextInput Escape releases focus and remains consumed by the UI");
        key(GLFW_KEY_SPACE);
        check(game.keyboard[GLFW_KEY_SPACE], "keyboard input reaches the game after TextInput loses focus");
        key(GLFW_KEY_SPACE, 0, GLFW_RELEASE);

        field->SetFocus();
        other->SetFocus();
        game.HandleChar(U'2');
        check(focused(other) && !field->focused && other->focused && other->GetText() == "2"
            && field->GetText() == "locked", "TextInput focus transfer routes committed text exclusively to the new field");
        game.HandleMouseMove({ -1600, -1600 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        check(!game.GetUIKeyboardHandler() && !other->focused,
            "TextInput loses focus when clicking outside all controls");
        game.HandleMouseMove({ -1180, -1180 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        check(focused(field), "TextInput receives keyboard focus through actual mouse dispatch");

        field->Update();
        field->SetText("abcdef");
        game.HandleMouseMove({ -1162, -1180 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseMove({ -1070, -1180 });
        field->Update();
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        field->Update();
        game.HandleChar(U'X');
        check(field->GetText() == "aXf" && focused(field)
            && game.uiHandler.TryGetPointer() != field.pointer,
            "TextInput mouse dragging selects text and releases mouse capture while preserving keyboard focus");

        field->SetText("abcdef");
        game.HandleMouseMove({ -1162, -1180 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseMove({ -1070, -1180 });
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleChar(U'X');
        check(field->GetText() == "aXf" && focused(field)
            && game.uiHandler.TryGetPointer() != field.pointer,
            "TextInput commits the final drag position when press, move and release occur before a frame update");

        auto hoverButton = root->Make<xx::Button>();
        hoverButton->Init(60, { 0, 160 }, 0, { 240, 48 });
        game.HandleMouseMove({ -1180, -1180 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseMove({ -1180, -1020 });
        check(focused(field) && field->focused && hoverButton->focused
            && game.uiHandler.TryGetPointer() == hoverButton.pointer,
            "hovering a button immediately after releasing TextInput preserves keyboard focus without a frame update");

        auto hoverSlider = root->Make<xx::Slider>();
        hoverSlider->Init(60, { 300, 160 }, 0, 48, 0, 200, 0, 0.5);
        game.HandleMouseMove({ -1180, -1180 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseMove({ -880, -1020 });
        check(focused(field) && field->focused && hoverSlider->focused
            && game.uiHandler.TryGetPointer() == hoverSlider.pointer,
            "hovering a slider immediately after releasing TextInput preserves keyboard focus without a frame update");
        hoverButton->LostFocus();
        hoverSlider->LostFocus();
        hoverButton->SwapRemove();
        hoverSlider->SwapRemove();
        game.uiHandler.Reset();

        field->LostFocus();
        field->onFocus = [&] { other->SetFocus(); };
        field->SetFocus();
        check(focused(other) && !field->focused && other->focused,
            "TextInput onFocus may transfer focus without leaving the original field focused");
        field->onFocus = [] {};
        field->SetFocus();

        other->onFocus = [&] { field->SetFocus(); };
        game.HandleMouseMove({ -1180, -1100 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        check(focused(field) && field->focused && !other->focused,
            "click focus callbacks can restore the previous TextInput without the mouse dispatcher clearing it");
        other->onFocus = [] {};

        auto cover = root->Make<xx::Button>();
        int coverClicks{};
        cover->Init(100, { 0, 0 }, 0, { 240, 48 });
        cover->onClicked = [&] { ++coverClicks; };
        game.HandleMouseMove({ -1180, -1180 });
        game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
        game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
        check(coverClicks == 1 && !game.GetUIKeyboardHandler() && !field->focused,
            "a higher-z button receives the click and clears the covered TextInput focus");
        cover->SwapRemove();
        game.uiHandler.Reset();

        field->SetFocus();
        root->enabled = false;
        auto previous = field->GetText();
        game.HandleChar(U'!');
        check(!game.GetUIKeyboardHandler() && !field->focused && field->GetText() == previous,
            "TextInput loses focus and refuses input when an ancestor is disabled");
        root->enabled = true;
        field->SetFocus();
        root->visible = false;
        game.HandleChar(U'!');
        check(!game.GetUIKeyboardHandler() && !field->focused && field->GetText() == previous,
            "TextInput loses focus and refuses input when an ancestor is hidden");
        root->visible = true;

        auto group = root->Make<xx::Node>();
        group->Init();
        auto detached = make(*group, { 0, 160 });
        detached->SetText("kept").SetFocus();
        group->SwapRemove();
        game.HandleChar(U'!');
        check(!game.GetUIKeyboardHandler() && !detached->focused && detached->GetText() == "kept",
            "TextInput loses focus when its ancestor is removed even while shared references keep it alive");

        game.SetUIKeyboardHandler({});
        game.uiHandler.Reset();
        game.uiAutoUpdates.Clear();
        for (auto& state : game.keyboard) state.Release();
        for (auto& state : game.mouse) state.Release();
        game.defaultSkin = std::move(previousSkin);
    }
}
