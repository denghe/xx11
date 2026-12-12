#pragma once

namespace window_smoke {

    struct Skin : xx::Skin {
        void OnFocus(xx::InteractionNode*) override {}
    };

    template<typename Check>
    void Run(xx::GameBase& game, Check&& check) {
        auto previousSkin = game.defaultSkin;
        auto previousMin = game.worldMinXY;
        auto previousMax = game.worldMaxXY;
        auto previousSize = game.windowSize;
        auto previousMouse = game.mousePos;
        auto previousDelta = game.delta;
        auto previousWheelTimeouts = game.wheelTimeouts;
        auto previousModals = std::move(game.uiModalStack);
        game.uiHandler.Reset();
        game.SetUIKeyboardHandler({});
        game.uiAutoUpdates.Clear();
        for (auto& button : game.mouse) button.Release();
        game.wheelTimeouts.fill(game.time);
        game.delta = 1.f / 60.f;
        game.windowSize = { 800, 600 };
        game.worldMinXY = { -400, -300 };
        game.worldMaxXY = { 400, 300 };

        auto skin = xx::MakeShared<Skin>();
        auto font = xx::MakeShared<xx::BMFont>();
        font->charArray.fill({});
        font->fontSize = font->lineHeight = 24;
        for (char32_t c = 32; c < 127; ++c) font->charArray[c].xadvance = 12;
        skin->font = font;
        xx::S9Cfg background;
        background.frame.uvRect = { 0, 0, 16, 16 };
        background.textureScale = 1;
        background.center = { 2, 2, 2, 2 };
        skin->scrollView.normal.background = background;
        skin->scrollView.normal.scrollBarTrack = skin->scrollView.normal.scrollBarThumb = background;
        skin->scrollView.normal.scrollBarWidth = skin->scrollView.normal.scrollBarHeight = 8;
        skin->scrollView.highlight = skin->scrollView.dark = skin->scrollView.normal;
        game.defaultSkin = skin;

        auto close = [](float a, float b) { return std::abs(a - b) < 0.01f; };
        auto same = [&](xx::XY a, xx::XY b) { return close(a.x, b.x) && close(a.y, b.y); };
        auto center = [](xx::Node const& node) { return (node.worldMinXY + node.worldMaxXY) * 0.5f; };
        auto click = [&](xx::XY point) {
            game.HandleMouseMove(point);
            game.BaseUpdate();
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.BaseUpdate();
        };
        auto maximumZ = [&](auto&& self, xx::Node const& node) -> int32_t {
            auto result = node.z;
            for (auto const& child : node.children) result = std::max(result, self(self, *child));
            return result;
        };
        auto minimumZ = [&](auto&& self, xx::Node const& node) -> int32_t {
            auto result = node.z;
            for (auto const& child : node.children) result = std::min(result, self(self, *child));
            return result;
        };

        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto window = root->Make<xx::Window>();
            window->Init(100, { -120, -60 }, 0, { 240, 1 }, "Empty window");
            auto& content = window->RefContent();
            auto startsEmpty = close(content.size.y, 32) && content.children[0]->children.Empty();
            auto tallerSkin = xx::MakeShared<Skin>(*skin);
            tallerSkin->window.titleHeight = 64;
            tallerSkin->window.borderWidth = 6;
            window->SetSkin(tallerSkin);
            auto keepsMinimum = close(content.size.y, 32);
            window->Minimize();
            auto minimized = window->IsMinimized() && !content.visible;
            window->Restore();
            check(startsEmpty && keepsMinimum && minimized && content.visible
                && close(content.size.y, 32) && content.children[0]->children.Empty(),
                "an empty Window keeps a 32-unit minimum content height across chrome changes and minimize/restore");
            root->Clear();
        }

        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto lower = root->Make<xx::Window>();
            lower->Init(100, { -300, -180 }, 0, { 360, 300 }, "Window A");
            auto exposed = lower->MakeContent<xx::Button>();
            exposed->Init(lower->RefContent().z + 2, { 20, 50 }, 0, { 80, 35 });
            int exposedClicks{}, coveredClicks{};
            exposed->onClicked = [&] { ++exposedClicks; };
            auto covered = lower->MakeContent<xx::Button>();
            covered->Init(lower->RefContent().z + 2, { 220, 150 }, 0, { 80, 35 });
            covered->onClicked = [&] { ++coveredClicks; };
            auto hidden = lower->MakeContent<xx::Button>();
            hidden->Init(lower->RefContent().z + 2, { 10, 10 }, 0, { 20, 20 });
            hidden->visible = false;
            hidden->enabled = false;
            auto upper = root->Make<xx::Window>();
            upper->Init(300, { -140, -100 }, 0, { 360, 300 }, "Window B");
            upper->BringToFront();
            root->FillTransRecursive();

            auto& minButton = lower->RefMinimizeButton();
            auto& maxButton = lower->RefMaximizeButton();
            auto& closeButton = lower->RefCloseButton();
            check(lower->RefTitle().text == U"Window A"
                && lower->RefTitle().worldMinXY.x < minButton.worldMinXY.x
                && minButton.worldMinXY.x < maxButton.worldMinXY.x
                && maxButton.worldMinXY.x < closeButton.worldMinXY.x
                && close(closeButton.worldMaxXY.x, lower->worldMaxXY.x - skin->window.borderWidth),
                "Window places its title at the left and minimize, maximize, close at the right");

            click(center(*covered));
            check(!coveredClicks, "a front Window's empty content blocks clicks on covered controls");
            click(center(*exposed));
            check(exposedClicks == 1 && minimumZ(minimumZ, *lower) > maximumZ(maximumZ, *upper),
                "clicking an exposed child raises the entire Window subtree and activates the child");

            auto beforeDrag = lower->position;
            auto titlePoint = lower->trans()({ 20, lower->size.y - skin->window.titleHeight * 0.5f });
            game.HandleMouseMove(titlePoint);
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseMove(titlePoint + xx::XY{ 45, -25 });
            game.BaseUpdate();
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.BaseUpdate();
            check(same(lower->position, beforeDrag + xx::XY{ 45, -25 })
                && game.uiHandler.TryGetPointer() != lower.pointer,
                "dragging a Window title moves its content and releases mouse capture");

            auto normalPosition = lower->position;
            auto normalSize = lower->size;
            click(center(minButton));
            check(lower->IsMinimized() && !lower->RefContent().visible
                && close(lower->size.y, skin->window.titleHeight),
                "the minimize button collapses a Window to its title bar");
            xx::List<xx::ZNode> drawn;
            xx::FillZNodes(drawn, lower.pointer, false);
            bool drawsContent{};
            for (auto const& entry : drawn) if (lower->RefContent().Owns(entry.n)) drawsContent = true;
            check(!drawsContent && !game.IsUIInputAllowed(exposed.pointer),
                "minimized Window descendants are excluded from drawing and input");
            auto minimizedTitle = lower->trans()({ 20, lower->size.y * 0.5f });
            auto minimizedMovement = xx::XY{ 32, 18 };
            game.HandleMouseMove(minimizedTitle);
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseMove(minimizedTitle + minimizedMovement);
            game.BaseUpdate();
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.BaseUpdate();
            normalPosition += minimizedMovement;
            lower->Restore();
            check(same(lower->position, normalPosition) && same(lower->size, normalSize)
                && lower->RefContent().visible && !hidden->visible && !hidden->enabled,
                "restoring a dragged minimized Window keeps its moved position and each child's availability");

            click(center(maxButton));
            check(lower->IsMaximized() && same(lower->worldMinXY, game.worldMinXY)
                && same(lower->worldMaxXY, game.worldMaxXY),
                "the maximize button fills the UI viewport");
            root->Resize(2);
            check(same(lower->worldMinXY, game.worldMinXY) && same(lower->worldMaxXY, game.worldMaxXY),
                "maximized Window bounds account for the UI root's scale");
            game.worldMinXY = { -480, -320 };
            game.worldMaxXY = { 480, 320 };
            game.windowSize = { 960, 640 };
            lower->RefreshLayout();
            check(same(lower->worldMinXY, game.worldMinXY) && same(lower->worldMaxXY, game.worldMaxXY),
                "maximized Window follows a resized viewport");
            lower->Restore();
            check(same(lower->position, normalPosition) && same(lower->size, normalSize),
                "restoring a maximized Window recovers the original local bounds");
            root->Resize(1);

            auto& view = lower->RefContent();
            view.InitContentSize(view.size + xx::XY{ 0, 500 });
            game.HandleMouseMove(center(view));
            game.BaseUpdate();
            auto scrollPosition = view.children[0]->position;
            auto modal = root->Make<xx::Window>();
            modal->Init(600, { -160, -120 }, 0, { 320, 240 }, "Modal");
            modal->SetModal();
            check(modal->IsModal() && modal->IsMaximized()
                && same(modal->worldMinXY, game.worldMinXY) && same(modal->worldMaxXY, game.worldMaxXY)
                && !game.IsUIInputAllowed(exposed.pointer) && game.IsUIInputAllowed(modal.pointer),
                "a modal Window fills the screen and restricts input to its descendants");
            auto oldCount = exposedClicks;
            click(center(*exposed));
            game.SetUIKeyboardHandler(xx::WeakFromThis((xx::MouseEventHandlerNode*)exposed.pointer));
            game.HandleMouseWheel(0, -1);
            game.BaseUpdate();
            check(exposedClicks == oldCount && game.uiKeyboardHandler.TryGetPointer() != exposed.pointer
                && same(view.children[0]->position, scrollPosition),
                "modal Window blocks background clicks, keyboard focus and polled scrolling");
            modal->Minimize();
            check(!modal->IsMinimized(), "a modal Window keeps its title and fullscreen content available");

            auto nested = root->Make<xx::Window>();
            nested->Init(800, 0, 0, { 320, 240 }, "Nested modal");
            nested->Maximize();
            nested->SetModal();
            check(!game.IsUIInputAllowed(modal.pointer) && game.IsUIInputAllowed(nested.pointer)
                && minimumZ(minimumZ, *nested) > maximumZ(maximumZ, *modal),
                "an already maximized Window becomes the foremost modal above an existing modal");
            nested->Close();
            check(!nested->parent && game.IsUIInputAllowed(modal.pointer)
                && !game.IsUIInputAllowed(exposed.pointer),
                "closing a nested modal Window restores the previous modal scope");
            modal->Close();
            check(!modal->parent && game.IsUIInputAllowed(exposed.pointer),
                "closing the last modal Window releases the background input scope");
            for (auto& button : game.mouse) button.Release();

            lower->BringToFront();
            game.SetUIKeyboardHandler(xx::WeakFromThis((xx::MouseEventHandlerNode*)exposed.pointer));
            int closeCalls{};
            lower->onClosed = [&] { ++closeCalls; };
            click(center(lower->RefCloseButton()));
            check(!lower->parent && closeCalls == 1 && !lower->Owns(game.uiKeyboardHandler.TryGetPointer())
                && !game.IsUIInputAllowed(exposed.pointer),
                "the close button detaches its Window, calls onClosed and clears descendant keyboard focus");
            root->enabled = false;
            check(!game.IsUIInputAllowed(&upper->RefCloseButton()),
                "a disabled Window ancestor blocks its otherwise enabled chrome buttons");
            root->Clear();
        }
        {
            game.uiHandler.Reset();
            game.SetUIKeyboardHandler({});
            for (auto& button : game.mouse) button.Release();
            game.wheelTimeouts.fill(game.time);
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto back = root->Make<xx::Window>();
            back->Init(100, { -200, -160 }, 0, { 400, 320 }, "Back scroll");
            auto front = root->Make<xx::Window>();
            front->Init(300, { -160, -120 }, 0, { 400, 320 }, "Front scroll");
            auto& backView = back->RefContent();
            auto& frontView = front->RefContent();
            backView.InitContentSize(backView.size + xx::XY{ 0, 500 });
            frontView.InitContentSize(frontView.size + xx::XY{ 0, 500 });
            backView.UpdateContentPosition({ 0, -250 });
            frontView.UpdateContentPosition({ 0, -250 });
            front->BringToFront();
            auto overlapPoint = frontView.trans()({ 120, 140 });
            game.HandleMouseMove(overlapPoint);
            game.BaseUpdate();
            check(game.IsUIHoverAllowed(&frontView) && !game.IsUIHoverAllowed(&backView),
                "overlapping Window scroll content grants hover only to the front view");
            auto beforeBack = backView.children[0]->position;
            auto beforeFront = frontView.children[0]->position;
            game.HandleMouseWheel(0, -1);
            game.BaseUpdate();
            check(same(backView.children[0]->position, beforeBack)
                && frontView.children[0]->position.y > beforeFront.y,
                "wheel scrolling changes only the front overflowing Window's content");
            for (auto& button : game.mouse) button.Release();
            game.wheelTimeouts.fill(game.time);
            auto child = front->MakeContent<xx::Button>();
            child->Init(frontView.z + 20, { 80, 370 }, 0, { 80, 40 });
            child->onClicked = [] {};
            front->BringToFront();
            game.HandleMouseMove(center(*child));
            game.BaseUpdate();
            check(game.IsUIHoverAllowed(child.pointer) && game.IsUIHoverAllowed(&frontView)
                && !game.IsUIHoverAllowed(&backView),
                "a high-z child button preserves hover for its owning front scroll view");
            beforeBack = backView.children[0]->position;
            beforeFront = frontView.children[0]->position;
            game.HandleMouseWheel(0, 1);
            game.BaseUpdate();
            check(same(backView.children[0]->position, beforeBack)
                && frontView.children[0]->position.y < beforeFront.y,
                "the front view still scrolls when the pointer is over its child button");
            root->Clear();
        }
        {
            game.uiHandler.Reset();
            game.SetUIKeyboardHandler({});
            game.uiAutoUpdates.Clear();
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto window = root->Make<xx::Window>();
            window->SetChromeButtonsVisible(false, true, false);
            window->Init(100, { -300, -180 }, 0, { 360, 300 }, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");
            auto& minimize = window->RefMinimizeButton();
            auto& maximize = window->RefMaximizeButton();
            auto& closeButton = window->RefCloseButton();
            auto rightEdge = [&] { return window->worldMaxXY.x - skin->window.borderWidth; };
            check(!minimize.visible && maximize.visible && !closeButton.visible
                && close(maximize.worldMaxXY.x, rightEdge()),
                "Window accepts chrome visibility before Init and right-aligns the remaining button");

            std::array<xx::Window::ChromeButton*, 3> buttons{ &minimize, &maximize, &closeButton };
            int clicks{};
            for (auto button : buttons) button->onClicked = [&] { ++clicks; };
            bool combinationsFit = true, hiddenExcluded = true;
            std::array<size_t, 4> titleLengths{};
            for (int mask = 0; mask < 8; ++mask) {
                window->SetChromeButtonsVisible(mask & 1, mask & 2, mask & 4);
                xx::List<xx::ZNode> drawn;
                xx::FillZNodes(drawn, window.pointer, false);
                auto nextEdge = rightEdge();
                int visibleCount{};
                for (int i = 2; i >= 0; --i) {
                    auto button = buttons[i];
                    auto expectedVisible = bool(mask & (1 << i));
                    combinationsFit &= button->visible == expectedVisible;
                    bool appears{};
                    for (auto const& entry : drawn) appears |= entry.n == button;
                    hiddenExcluded &= appears == expectedVisible
                        && game.IsUIInputAllowed(button) == expectedVisible;
                    if (!expectedVisible) continue;
                    combinationsFit &= close(button->worldMaxXY.x, nextEdge);
                    nextEdge = button->worldMinXY.x;
                    ++visibleCount;
                }
                combinationsFit &= window->RefTitle().worldMaxXY.x < nextEdge;
                titleLengths[visibleCount] = window->RefTitle().text.size();
            }
            check(combinationsFit && titleLengths[0] > titleLengths[1]
                && titleLengths[1] > titleLengths[2] && titleLengths[2] > titleLengths[3],
                "all chrome visibility combinations compact at the right and return freed space to the title");
            check(hiddenExcluded, "hidden Window chrome is excluded from drawing and UI input");

            auto oldCloseCenter = center(closeButton);
            game.HandleMouseMove(oldCloseCenter);
            game.BaseUpdate();
            auto wasFocused = closeButton.focused && game.uiHandler.TryGetPointer() == &closeButton;
            closeButton.hovered = true;
            window->SetChromeButtonsVisible(false, false, false);
            auto focusReleased = !closeButton.focused && !closeButton.hovered
                && game.uiHandler.TryGetPointer() != &closeButton;
            click(oldCloseCenter);
            check(wasFocused && focusReleased && !clicks,
                "hiding focused chrome releases hover capture and prevents clicks at its previous bounds");

            window->SetChromeButtonsVisible();
            maximize.visible = false;
            window->RefreshLayout();
            check(minimize.visible && !maximize.visible && closeButton.visible
                && close(minimize.worldMaxXY.x, closeButton.worldMinXY.x),
                "direct chrome visibility changes compact after RefreshLayout");
            auto visibilityKept = [&] { return minimize.visible && !maximize.visible && closeButton.visible; };
            window->Maximize();
            bool kept = visibilityKept();
            window->Minimize();
            kept &= visibilityKept();
            window->Restore();
            kept &= visibilityKept();
            window->Restore();
            auto replacementSkin = xx::MakeShared<Skin>(*skin);
            replacementSkin->window.buttonWidth = 52;
            window->SetSkin(replacementSkin);
            check(kept && visibilityKept()
                && close(minimize.worldMaxXY.x, closeButton.worldMinXY.x)
                && close(closeButton.size.x, 52),
                "Window state transitions and skin replacement preserve chrome visibility");
            root->Clear();
        }
        {
            game.uiHandler.Reset();
            game.SetUIKeyboardHandler({});
            game.uiAutoUpdates.Clear();
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto window = root->Make<xx::Window>();
            auto frameSkin = xx::MakeShared<Skin>(*skin);
            auto texture = xx::MakeShared<xx::GLTexture>();
            auto& cfg = frameSkin->window;
            cfg.textColor = { 40, 80, 120, 160 };
            cfg.minimizeFrame = xx::Frame(texture, 10, 20, 16, 10);
            cfg.maximizeFrame = xx::Frame(texture, 30, 20, 15, 15);
            cfg.restoreFrame = xx::Frame(texture, 50, 20, 12, 12);
            cfg.closeFrame = xx::Frame(texture, 70, 20, 72, 24);
            window->SetSkin(frameSkin);
            window->Init(100, { -300, -180 }, 0, { 360, 300 }, "Frame chrome");
            auto& minimize = window->RefMinimizeButton();
            auto& maximize = window->RefMaximizeButton();
            auto& closeButton = window->RefCloseButton();

            // Inspect submissions only. A shared texture avoids committing a GPU batch.
            auto previousRect = game.uiTextInputRect;
            auto previousShader = game.shader;
            auto& quad = game.shaderQuad;
            auto previousCount = quad.count;
            auto previousTexture = quad.lastTexture;
            game.uiTextInputRect = xx::Frame(texture, 0, 0, 2, 2);
            game.shader = &quad;
            auto capture = [&](xx::Window::ChromeButton& button) {
                quad.count = 0;
                quad.lastTexture = nullptr;
                button.Draw();
                return std::vector<xx::Shader_QuadData>(quad.data.get(), quad.data.get() + quad.count);
            };
            auto uses = [](auto const& submissions, xx::Frame const& frame) {
                return submissions.size() == 1 && submissions[0].texRect.data == frame.uvRect.data;
            };
            auto solidOnly = [&](auto const& submissions, size_t count) {
                if (submissions.size() != count) return false;
                for (auto const& item : submissions)
                    if (item.texRect.data != game.uiTextInputRect.uvRect.data) return false;
                return true;
            };
            check(uses(capture(minimize), cfg.minimizeFrame)
                && uses(capture(maximize), cfg.maximizeFrame)
                && uses(capture(closeButton), cfg.closeFrame),
                "normal Window chrome replaces each procedural icon with its configured Frame");
            window->Minimize();
            auto minimizedIcon = capture(minimize);
            window->Restore();
            window->Maximize();
            auto maximizedIcon = capture(maximize);
            window->Restore();
            check(uses(minimizedIcon, cfg.restoreFrame) && uses(maximizedIcon, cfg.restoreFrame)
                && uses(capture(maximize), cfg.maximizeFrame),
                "minimized and maximized chrome select restoreFrame and restore the normal icon afterward");

            cfg.restoreFrame = xx::Frame{};
            cfg.closeFrame = xx::Frame{};
            window->Minimize();
            minimizedIcon = capture(minimize);
            window->Restore();
            window->Maximize();
            maximizedIcon = capture(maximize);
            window->Restore();
            check(solidOnly(minimizedIcon, 2) && solidOnly(maximizedIcon, 8)
                && solidOnly(capture(closeButton), 2) && uses(capture(minimize), cfg.minimizeFrame),
                "missing state Frames use their original symbols independently of other configured Frames");
            cfg.maximizeFrame.uvRect.w = 0;
            auto zeroWidthIcon = capture(maximize);
            cfg.maximizeFrame.uvRect.w = 15;
            cfg.maximizeFrame.uvRect.h = 0;
            check(solidOnly(zeroWidthIcon, 4) && solidOnly(capture(maximize), 4),
                "zero-width and zero-height chrome Frames fall back to the original drawing");

            root->scale = { 2, 3 };
            root->FillTransRecursive();
            minimize.alpha = .5f;
            auto icon = capture(minimize);
            auto centered = [&](xx::Shader_QuadData const& item, xx::Node const& button) {
                auto dimensions = xx::XY{ float(item.texRect.w), float(item.texRect.h) } * item.scale;
                return same(item.pos + (xx::XY{ .5f, .5f } - item.anchor) * dimensions, center(button));
            };
            check(uses(icon, cfg.minimizeFrame) && same(icon[0].scale, minimize.worldScale)
                && centered(icon[0], minimize) && icon[0].color == xx::RGBA8{ 127, 127, 127, 127 },
                "small chrome Frames remain at their natural size, center under parent scaling and preserve image colors and alpha");
            minimize.enabled = false;
            icon = capture(minimize);
            check(uses(icon, cfg.minimizeFrame) && icon[0].color == xx::RGBA8{ 38, 38, 38, 38 },
                "disabled chrome Frames keep the existing dimmed alpha");
            cfg.closeFrame = xx::Frame(texture, 70, 20, 72, 24);
            icon = capture(closeButton);
            check(uses(icon, cfg.closeFrame) && centered(icon[0], closeButton)
                && close(icon[0].scale.x / closeButton.worldScale.x, .5f)
                && close(icon[0].scale.y / closeButton.worldScale.y, .5f),
                "oversized chrome Frames shrink uniformly into the button's inset area");
            closeButton.hovered = true;
            icon = capture(closeButton);
            check(icon.size() == 2 && icon[0].texRect.data == game.uiTextInputRect.uvRect.data
                && icon[0].color == cfg.closeHoverColor && icon[1].texRect.data == cfg.closeFrame.uvRect.data,
                "custom chrome Frames retain the existing close-button hover background");

            game.uiTextInputRect = std::move(previousRect);
            quad.count = previousCount;
            quad.lastTexture = previousTexture;
            game.shader = previousShader;
            root->Clear();
        }
        game.uiHandler.Reset();
        game.SetUIKeyboardHandler({});
        game.uiAutoUpdates.Clear();
        game.uiModalStack = std::move(previousModals);
        for (auto& button : game.mouse) button.Release();
        game.defaultSkin = std::move(previousSkin);
        game.worldMinXY = previousMin;
        game.worldMaxXY = previousMax;
        game.windowSize = previousSize;
        game.mousePos = previousMouse;
        game.delta = previousDelta;
        game.wheelTimeouts = previousWheelTimeouts;
    }
}
