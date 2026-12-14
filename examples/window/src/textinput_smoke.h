#pragma once

namespace textinput_smoke {

    template<typename Check>
    void Run(xx::GameBase& game, Check&& check) {
        game.SetUIKeyboardHandler({});
        game.uiHandler.Reset();
        game.uiAutoUpdates.Clear();
        for (auto& state : game.keyboard) state.Release();
        for (auto& state : game.mouse) state.Release();
        auto font = xx::MakeShared<xx::BMFont>();
        font->charArray.fill({});
        font->fontSize = font->lineHeight = 24;
        xx::TextInputDefaults defaults;
        defaults.font = font;
        defaults.paddings = { 4, 8, 4, 8 };
        auto root = xx::MakeShared<xx::Node>();
        root->InitRoot(1);
        root->position = { -1200, -1200 };
        root->FillTrans();
        auto make = [&](xx::Node& parent, xx::XY position) {
            auto field = parent.Make<xx::TextInput>();
            field->Init(50, position, 0, { 240, 48 }, 24, defaults);
            return field;
        };
        {
            auto cfg = defaults;
            static int stateChanges;
            stateChanges = 0;
            cfg.onStateChanged = [](xx::TextInput& input, xx::UIState state) {
                ++stateChanges;
                input.SetColorplus(state == xx::UIState::Disabled ? .5f : state == xx::UIState::Highlight ? 2.f : 1.f);
            };
            auto probe = root->Make<xx::TextInput>();
            probe->BeginInit(50, 0, 0, { 240, 48 }, 24).SetDefaults(cfg);
            probe->color = 0x00FF00_rgb;
            probe->Commit();
            cfg = {};
            probe->FillTrans();
            check(stateChanges == 1 && probe->color == 0x00FF00_rgb && probe->paddings.left == 8,
                "TextInput copies defaults once and preserves local overrides during layout");
            probe->SetFocus();
            probe->selected = true;
            probe->LostFocus();
            check(stateChanges == 2 && probe->RefBackground().s9.colorplus == 2.f,
                "TextInput does not repeat its state callback while selected and focused overlap");
            probe->SetEnabledRecursive(false);
            probe->FillTrans();
            check(stateChanges == 3 && probe->RefBackground().s9.colorplus == .5f,
                "TextInput disabled state takes precedence over selection");
            probe->SwapRemove();
            game.UpdateUI();
        }
        {
            auto picker = root->Make<xx::ColorPicker>();
            xx::ColorPickerDefaults cfg;
            cfg.font = font;
            cfg.onStateChanged = [](xx::ColorPicker& control, xx::UIState state) {
                control.SetColorplus(state == xx::UIState::Highlight ? 2.f : 1.f);
            };
            picker->BeginInit(50, 0, 0, { 240, 160 }).SetDefaults(cfg);
            picker->RefHexText().z = 123;
            picker->RefHexText().txt.fontSize = 17;
            picker->Commit();
            cfg = {};
            auto scheduled = [&] {
                int count = 0;
                for (auto& slot : game.uiAutoUpdates) if (slot.TryGetPointer() == picker.pointer) ++count;
                return count;
            };
            auto inside = picker->worldMinXY + xx::XY{ 40, 80 };
            auto outside = picker->worldMinXY - xx::XY{ 20, 20 };
            check(!scheduled() && picker->RefHexText().txt.bmf == font && picker->RefHexText().z == 123,
                "ColorPicker keeps its initialized label without idle updates");
            game.HandleMouseMove(inside);
            game.UpdateUI();
            check(scheduled() == 1 && picker->focused && picker->RefHexText().txt.colorplus == 2.f
                && picker->RefBackground().s9.colorplus == 2.f,
                "ColorPicker hover schedules one update and highlights the label and background");
            game.HandleMouseMove(outside);
            game.UpdateUI();
            check(!scheduled() && !picker->focused && picker->RefHexText().txt.colorplus == 1.f,
                "ColorPicker hover exit restores brightness and unregisters updates");
            int changes{};
            picker->onChanged = [&](xx::RGBA8) { ++changes; };
            game.mousePos = inside;
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseMove(outside);
            game.UpdateUI();
            auto captured = scheduled() == 1 && game.uiHandler.TryGetPointer() == picker.pointer;
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.UpdateUI();
            check(captured && !scheduled() && !picker->focused && changes == 1
                && picker->RefHexText().z == 123 && picker->RefHexText().txt.bmf == font && picker->RefHexText().txt.fontSize == 17,
                "ColorPicker direct press tracks a drag outside and unregisters on release");

            auto at = [&](float x, float y) { return picker->worldMinXY + xx::XY{ x, y } * picker->worldScale; };
            auto press = [&](xx::XY p) {
                game.HandleMouseMove(p);
                game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            };
            auto release = [&] { game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT); };
            picker->SetColor(xx::RGBA8_Red).FillTransRecursive();
            changes = 0;
            press(at(12, 20));
            game.HandleMouseMove(at(120, 20));
            release();
            game.HandleMouseMove(outside);
            game.UpdateUI();
            check(picker->color == xx::RGBA8{ 255, 0, 0, 128 } && changes == 1 && !scheduled()
                && picker->RefHexText().txt.text == U"#FF000080",
                "ColorPicker samples a fast drag at release before another move or UI update");

            int formats{};
            picker->colorToString = [&](xx::RGBA8 c) { ++formats; return xx::ColorPicker::ToHex(c, false); };
            picker->callbackWhenDragging = true;
            press(at(120, 46));
            game.UpdateUI();
            auto initialFormats = formats;
            game.UpdateUI();
            game.UpdateUI();
            release();
            game.UpdateUI();
            check(picker->color == xx::RGBA8{ 0, 255, 255, 128 } && changes == 2 && formats == initialFormats
                && picker->RefHexText().txt.text == U"#00FFFF",
                "ColorPicker skips stationary drag work and avoids a duplicate live callback on release");
            press(at(120, 46));
            game.UpdateUI();
            game.HandleMouseMove(at(84, 46));
            release();
            check(picker->color == xx::RGBA8{ 0, 255, 0, 128 } && changes == 3,
                "ColorPicker live mode reports an unsampled final movement once");
            game.HandleMouseMove(outside);
            game.UpdateUI();

            picker->colorToString = {};
            picker->SetColorEx(picker->color).SetHSVEx(1. / 3, 1, 1);
            check(changes == 3 && picker->RefHexText().txt.text == U"#00FF0080",
                "ColorPicker same-value setters refresh the formatter without notifications");
            picker->SetColor(xx::RGBA8_Black);
            auto retained = picker->hue == 1. / 3 && picker->saturation == 1;
            picker->SetColor(xx::RGBA8_Gray);
            check(retained && picker->hue == 1. / 3 && picker->saturation == 0 && changes == 3,
                "ColorPicker silent black and gray setters preserve hue and black retains saturation");

            auto& label = picker->RefHexText();
            auto minSize = picker->GetMinSize();
            picker->size = minSize - xx::XY{ 1, 0 };
            picker->FillTransRecursive();
            auto tooNarrow = !label.visible && !picker->OnMouseMove();
            picker->size = minSize - xx::XY{ 0, 1 };
            picker->FillTransRecursive();
            auto tooShort = !label.visible && !picker->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
            picker->size = minSize;
            picker->FillTransRecursive();
            check(minSize == xx::XY{ 117, 98 } && tooNarrow && tooShort && label.visible,
                "ColorPicker minimum size follows the label font and hides invalid layouts from drawing and input");
            picker->size = { 240, 160 };
            picker->previewWidth = 0;
            picker->FillTransRecursive();
            check(!label.visible && picker->GetMinSize() == xx::XY{ 25, 77 },
                "ColorPicker without a preview uses the full width and hides its hex label");
            picker->previewWidth = 84;
            picker->SetVisibleRecursive(false);
            picker->SetColorEx({ 1, 2, 3, 64 });
            check(!label.visible, "ColorPicker refresh keeps a hidden hex label hidden");
            picker->SetVisibleRecursive(true);
            picker->FillTransRecursive();

            auto edit = [&] {
                press(at(186, 70));
                release();
                game.UpdateUI();
            };
            auto type = [&](std::u32string_view text) { for (auto c : text) game.HandleChar(c); };
            auto submit = [&] { game.HandleKey(GLFW_KEY_ENTER, GLFW_PRESS, 0); };
            changes = 0;
            edit();
            auto input = game.GetUIKeyboardHandler().As<xx::TextInput>();
            check(input && input->GetText() == "#01020340" && !label.visible,
                "ColorPicker opens an editable, selectable straight RGBA hex value");
            type(U"#FF00Q0");
            submit();
            check(input && input.pointer == game.GetUIKeyboardHandler().pointer && !changes
                && picker->GetColorText() == "#01020340", "ColorPicker rejects invalid hex without discarding the edit");
            type(U"#AbcdEF20");
            submit();
            check(!game.GetUIKeyboardHandler() && picker->children.len == 1 && label.visible
                && label.txt.text == U"#ABCDEF20" && picker->color == xx::RGBA8{ 171, 205, 239, 32 } && changes == 1,
                "ColorPicker applies mixed-case RGBA hex with Enter and restores the label");
            edit();
            type(U"102030");
            submit();
            check(picker->GetColorText() == "#10203020" && changes == 2,
                "ColorPicker accepts unprefixed RGB and keeps the previous alpha");
            edit();
            type(U"FFFFFF");
            game.HandleKey(GLFW_KEY_ESCAPE, GLFW_PRESS, 0);
            check(!game.GetUIKeyboardHandler() && label.visible && picker->GetColorText() == "#10203020" && changes == 2,
                "ColorPicker cancels uncommitted hex on Escape");
            edit();
            type(U"010203");
            press(outside);
            release();
            game.UpdateUI();
            check(!game.GetUIKeyboardHandler() && picker->children.len == 1 && label.visible
                && picker->GetColorText() == "#10203020" && changes == 2,
                "ColorPicker discards pending hex on outside click without retaining a hidden editor");
            edit();
            picker->alphaEnabled = false;
            picker->showHexText = false;
            picker->FillTransRecursive();
            check(!game.GetUIKeyboardHandler() && !label.visible && picker->children.len == 1
                && picker->GetColorText() == "#102030" && picker->alphaValue == 1 && picker->color.a == 255,
                "ColorPicker closes the editor and normalizes alpha when layout options change");
            game.HandleMouseMove(outside);
            game.UpdateUI();
            picker->SwapRemove();
        }
        {
            auto picker = root->Make<xx::ColorPicker>();
            xx::ColorPickerDefaults cfg;
            cfg.font = font;
            picker->Init(50, 0, 0, { 240, 160 }, { 1, 2, 3, 64 }, false, cfg);
            auto opaque = [&] { return picker->color.a == 255 && picker->alphaValue == 1; };
            auto initialized = opaque() && picker->GetColorText() == "#010203";
            picker->SetColorEx({ 4, 5, 6, 0 });
            auto rgb = opaque() && picker->GetColorText() == "#040506";
            picker->SetHSVEx(.5, 1, 1, .5);
            check(initialized && rgb && opaque() && picker->color == 0x00FFFF_rgb && !picker->onChanged,
                "ColorPicker without alpha stays opaque on Init, SetColorEx and SetHSVEx without a listener");
            picker->SwapRemove();
        }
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
        xx::SliderDefaults sliderDefaults;
        sliderDefaults.font = font;
        hoverSlider->Init(60, { 300, 160 }, 0, 48, 0, 200, 0, 0.5, sliderDefaults);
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

        // Capture submitted instances without a window or a GPU batch commit.
        // At 24.75 pixels per character, the tail exceeds float's integer precision.
        {
            auto texture = xx::MakeShared<xx::GLTexture>();
            auto drawingFont = xx::MakeShared<xx::BMFont>();
            drawingFont->charArray.fill({});
            drawingFont->fontSize = 1;
            drawingFont->lineHeight = 2;
            auto& glyph = drawingFont->charArray['A'];
            glyph.width = glyph.height = 1;
            glyph.xadvance = 2;
            glyph.texId = texture.pointer;
            field->SetFont(drawingFont).SetFontSize(12.375f);
            auto& quad = game.shaderQuad;
            auto previousShader = game.shader;
            auto previousCount = quad.count;
            auto previousTexture = quad.lastTexture;
            game.shader = &quad;
            auto capture = [&](xx::TextInput& target) -> std::vector<xx::Shader_QuadData> {
                quad.count = 0;
                quad.lastTexture = nullptr;
                target.Draw();
                return std::vector<xx::Shader_QuadData>(quad.data.get(), quad.data.get() + quad.count);
            };
            field->SetText(std::u32string(64, U'A'));
            std::vector<xx::Shader_QuadData> shortTail = capture(*field);
            field->SetText(std::u32string(1000000, U'A'));
            std::vector<xx::Shader_QuadData> longTail = capture(*field);
            bool same = !longTail.empty() && longTail.size() == shortTail.size() && longTail.size() < 32;
            for (size_t i = 0; same && i < longTail.size(); ++i) {
                auto const& a = shortTail[i];
                auto const& b = longTail[i];
                same = a.pos == b.pos && a.scale == b.scale && a.texRect.data == b.texRect.data;
            }
            check(same, "million-character text submits only visible glyphs with the same precise tail layout as short text");
            auto const& p = defaults.paddings;
            xx::XY min = field->worldMinXY + p.LeftBottom() * field->worldScale;
            xx::XY max = min + (field->size - p.Total()) * field->worldScale;
            bool clipped = !longTail.empty();
            for (auto const& q : longTail) {
                auto end = q.pos + xx::XY{ (float)q.texRect.w, (float)q.texRect.h } * q.scale;
                clipped = clipped && q.pos.x >= min.x && q.pos.y >= min.y && end.x <= max.x && end.y <= max.y;
            }
            check(clipped && longTail.front().texRect.w == 1 && longTail.front().texRect.h == 1
                && longTail.front().scale.x > 0 && longTail.front().scale.x < 12.375f,
                "TextInput keeps a partially visible one-texel glyph with precisely clipped geometry");
            field->SetText("").SetPlaceholder(std::u32string(1000000, U'A'));
            std::vector<xx::Shader_QuadData> hint = capture(*field);
            check(!hint.empty() && hint.size() < 32 && field->GetCaretPosition() == 0,
                "million-character placeholder submits only its visible prefix and keeps the caret at zero");

            drawingFont->fontSize = drawingFont->lineHeight = 10;
            glyph.x = 40;
            glyph.y = 60;
            glyph.width = glyph.height = glyph.xadvance = 10;
            glyph.xoffset = -2;
            auto clippedField = root->Make<xx::TextInput>();
            clippedField->Init(50, { 300, 240 }, 0, { 22.5f, 14.5f }, 10, defaults)
                .SetFont(drawingFont).SetText("A").SetCaretPosition(0);
            xx::XY clippedMin = clippedField->worldMinXY + p.LeftBottom() * clippedField->worldScale;
            xx::XY clippedMax = clippedMin + xx::XY{ 6.5f, 6.5f };
            std::vector<xx::Shader_QuadData> clippedGlyph = capture(*clippedField);
            auto hasGeometry = [](xx::Shader_QuadData const& q, xx::XY pos, xx::XY size) {
                auto actual = xx::XY{ q.texRect.w, q.texRect.h } * q.scale;
                return q.pos == pos && std::abs(actual.x - size.x) < 0.0001f
                    && std::abs(actual.y - size.y) < 0.0001f;
            };
            check(clippedGlyph.size() == 1 && clippedGlyph[0].texRect.data == xx::UVRect{ 42, 61, 7, 8 }.data
                && hasGeometry(clippedGlyph[0], clippedMin, { 6.5f, 6.5f }),
                "TextInput clips all four glyph edges with outward-rounded atlas UVs and exact geometry");
            clippedField->SetCaretPosition(1);
            std::vector<xx::Shader_QuadData> scrolledGlyph = capture(*clippedField);
            check(scrolledGlyph.size() == 1 && scrolledGlyph[0].texRect.data == xx::UVRect{ 47, 61, 3, 8 }.data
                && hasGeometry(scrolledGlyph[0], clippedMin, { 2.5f, 6.5f }),
                "TextInput recomputes atlas UVs after fractional horizontal scrolling without sampling adjacent glyphs");

            // Share the glyph texture with the selection and caret, then put
            // ordinary quads on both sides of the focused input's submissions.
            auto previousRect = game.uiTextInputRect;
            game.uiTextInputRect = xx::Frame(texture, 80, 90, 1, 1);
            clippedField->SetFocus();
            clippedField->SetSelection(0, 1);
            quad.count = 0;
            quad.lastTexture = nullptr;
            auto previousDrawCalls = game.drawCall;
            game.Quad().Draw(texture.pointer, { 0, 0, 1, 1 });
            clippedField->Draw();
            game.Quad().Draw(texture.pointer, { 0, 0, 1, 1 });
            bool sameBatch = game.shader == &quad && quad.count == 5
                && quad.lastTexture == texture.pointer && game.drawCall == previousDrawCalls;
            if (sameBatch) {
                for (int i = 1; i <= 3; ++i) {
                    auto const& q = quad.data[i];
                    auto end = q.pos + xx::XY{ q.texRect.w, q.texRect.h } * q.scale;
                    sameBatch = sameBatch && q.pos.x >= clippedMin.x && q.pos.y >= clippedMin.y
                        && end.x <= clippedMax.x && end.y <= clippedMax.y;
                }
                sameBatch = sameBatch && quad.data[1].texRect.data == game.uiTextInputRect.uvRect.data
                    && quad.data[3].texRect.data == game.uiTextInputRect.uvRect.data;
            }
            check(sameBatch, "TextInput selection, glyph and caret stay clipped and batch with adjacent Shader_Quad draws");
            clippedField->LostFocus();
            clippedField->SwapRemove();
            game.uiTextInputRect = std::move(previousRect);
            quad.count = previousCount;
            quad.lastTexture = previousTexture;
            game.shader = previousShader;
        }

        {
            auto editor = make(*root, { 300, 240 });
            editor->SetPlaceholder(U"hint\u4e2d\U0001f600").SetFocus();
            int notifications{};
            std::string observed;
            editor->onChanged = [&](std::string const& value) { ++notifications; observed = value; };
            std::u32string model;
            constexpr char32_t scalars[]{ U'A', U'\u00a2', U'\u4e2d', U'\U0001f600' };
            bool utf8Edits = editor->GetText().empty();
            for (auto c : scalars) {
                editor->OnChar(c);
                model += c;
                utf8Edits = utf8Edits && editor->GetText() == xx::StringU32ToU8(model)
                    && observed == editor->GetText();
            }
            check(utf8Edits && notifications == 4,
                "incremental typing encodes one through four byte scalars and replaces the placeholder");
            for (size_t i = 0; i < std::size(scalars); ++i) {
                editor->OnKey(GLFW_KEY_BACKSPACE, GLFW_PRESS, 0);
                model.pop_back();
                utf8Edits = utf8Edits && editor->GetText() == xx::StringU32ToU8(model)
                    && observed == editor->GetText();
            }
            check(utf8Edits && notifications == 8 && editor->GetText32().empty(),
                "incremental Backspace removes complete UTF-8 scalars and restores the placeholder");

            auto before = notifications;
            editor->SetMaxLength(4).SetText(U"A\u00a2\u4e2d\U0001f600Z");
            check(editor->GetText() == xx::StringU32ToU8(U"A\u00a2\u4e2d\U0001f600") && notifications == before,
                "silent SetText builds UTF-8 for the truncated value rather than the unfiltered source");
            editor->SetSelection(1, 2);
            editor->OnChar(U'\u00a2');
            check(notifications == before && editor->GetCaretPosition() == 2,
                "replacing a selected scalar with itself collapses selection without notifying");
            editor->OnKey(GLFW_KEY_RIGHT, GLFW_PRESS, 0);
            check(editor->GetCaretPosition() == 3,
                "same-content replacement leaves no stale selection for subsequent navigation");
            editor->SetSelection(2, 4);
            editor->OnChar(U'Z');
            editor->SetMaxLength(2);
            check(editor->GetText() == xx::StringU32ToU8(U"A\u00a2") && notifications == before + 1,
                "SetMaxLength trims the UTF-8 tail silently after an incremental selection replacement");
            editor->SetMaxLength(0).SetText(U"\U0001f600\u4e2d\u00a2A");
            auto cachedValue = editor->GetText();
            editor->SetFontSize(18).SetFont(font).SetFont({});
            check(editor->GetText() == cachedValue && notifications == before + 1,
                "font and size changes preserve cached UTF-8 and do not emit text changes");
            editor->SetTextEx(cachedValue);
            check(notifications == before + 1,
                "SetTextEx with the same UTF-8 value does not notify after silent setters");

            // Compare edits with a separate Unicode model. Each replacement
            // chooses its own range, so byte boundaries drift in both directions.
            editor->SetText(U"A\u00a2\u4e2d\U0001f600Z");
            model = editor->GetText32();
            size_t limit{};
            uint32_t random = 0x361f284bu;
            auto next = [&] { random = random * 1664525u + 1013904223u; return random; };
            bool differential = true;
            for (int iteration = 0; iteration < 400; ++iteration) {
                auto anchor = next() % (model.size() + 1), caret = next() % (model.size() + 1);
                editor->SetSelection(anchor, caret);
                auto first = std::min(anchor, caret), last = std::max(anchor, caret);
                auto old = model;
                auto oldNotifications = notifications;
                auto operation = next() % 6;
                bool mayNotify = operation < 3 || operation == 4;
                if (operation == 0) {
                    auto c = scalars[next() % std::size(scalars)];
                    std::u32string inserted;
                    if (!limit || model.size() - (last - first) < limit) inserted += c;
                    model.replace(first, last - first, inserted);
                    caret = first + inserted.size();
                    editor->OnChar(c);
                }
                else if (operation == 1 || operation == 2) {
                    if (first == last) {
                        if (operation == 1 && first) --first;
                        else if (operation == 2 && last < model.size()) ++last;
                    }
                    model.erase(first, last - first);
                    caret = first;
                    editor->OnKey(operation == 1 ? GLFW_KEY_BACKSPACE : GLFW_KEY_DELETE, GLFW_PRESS, 0);
                }
                else if (operation == 3) {
                    limit = next() % 13;
                    if (limit && model.size() > limit) model.resize(limit);
                    caret = std::min(caret, model.size());
                    editor->SetMaxLength(limit);
                }
                else if (operation == 4) {
                    if (next() & 1) {
                        model.clear();
                        auto length = next() % 12;
                        for (uint32_t i = 0; i < length; ++i) model += scalars[next() % std::size(scalars)];
                        if (limit && model.size() > limit) model.resize(limit);
                    }
                    caret = model.size();
                    editor->SetTextEx(model);
                }
                else editor->SetFontSize(16.f + next() % 8);
                auto expected = xx::StringU32ToU8(model);
                auto shouldNotify = mayNotify && old != model;
                differential = differential && editor->GetText32() == model && editor->GetText() == expected
                    && editor->GetCaretPosition() == caret
                    && notifications == oldNotifications + (shouldNotify ? 1 : 0)
                    && (!shouldNotify || observed == expected);
            }
            check(differential,
                "400 deterministic Unicode edits match an independent model for text, UTF-8, caret and notifications");

            editor->SetMaxLength(0).SetText("outer");
            int depth{}, reentrantCalls{};
            bool stableChanged = true;
            editor->onChanged = [&](std::string const& value) {
                ++reentrantCalls;
                auto snapshot = value;
                if (depth == 0) {
                    stableChanged = stableChanged && value == "outerA";
                    ++depth;
                    editor->SetText(U"silent\u4e2d");
                    stableChanged = stableChanged && value == snapshot;
                    editor->OnChar(U'\U0001f600');
                    stableChanged = stableChanged && value == snapshot;
                    editor->SetTextEx("final"); // Already set by the inner callback.
                    --depth;
                }
                else {
                    stableChanged = stableChanged && value == xx::StringU32ToU8(U"silent\u4e2d\U0001f600");
                    editor->SetText("final");
                    stableChanged = stableChanged && value == snapshot;
                }
            };
            editor->OnChar(U'A');
            check(stableChanged && reentrantCalls == 2 && editor->GetText() == "final",
                "onChanged keeps each argument stable across nested edits and same-value setters do not notify");

            editor->onChanged = [&](std::string const& value) { ++notifications; observed = value; };
            editor->SetText(U"submitted\U0001f600");
            bool stableSubmitted{};
            editor->onSubmit = [&](std::string const& value) {
                auto snapshot = value;
                editor->OnChar(U'\u4e2d');
                editor->SetMaxLength(2);
                stableSubmitted = value == snapshot && value == xx::StringU32ToU8(U"submitted\U0001f600");
            };
            editor->OnKey(GLFW_KEY_ENTER, GLFW_PRESS, 0);
            check(stableSubmitted && editor->GetText() == "su",
                "onSubmit retains its original UTF-8 argument while callbacks type and silently truncate the editor");
            editor->LostFocus();
            editor->onChanged = [](std::string const&) {};
            editor->onSubmit = [](std::string const&) {};
        }

        game.SetUIKeyboardHandler({});
        game.uiHandler.Reset();
        game.uiAutoUpdates.Clear();
        for (auto& state : game.keyboard) state.Release();
        for (auto& state : game.mouse) state.Release();
    }
}
