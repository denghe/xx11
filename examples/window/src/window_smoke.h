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
            auto lower = root->Make<xx::UIWindow>();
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
            auto upper = root->Make<xx::UIWindow>();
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
                "UIWindow places its title at the left and minimize, maximize, close at the right");

            click(center(*covered));
            check(!coveredClicks, "a front UIWindow's empty content blocks clicks on covered controls");
            click(center(*exposed));
            check(exposedClicks == 1 && minimumZ(minimumZ, *lower) > maximumZ(maximumZ, *upper),
                "clicking an exposed child raises the entire UIWindow subtree and activates the child");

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
                "dragging a UIWindow title moves its content and releases mouse capture");

            auto normalPosition = lower->position;
            auto normalSize = lower->size;
            click(center(minButton));
            check(lower->IsMinimized() && !lower->RefContent().visible
                && close(lower->size.y, skin->window.titleHeight),
                "the minimize button collapses a UIWindow to its title bar");
            xx::List<xx::ZNode> drawn;
            xx::FillZNodes(drawn, lower.pointer, false);
            bool drawsContent{};
            for (auto const& entry : drawn) if (lower->RefContent().Owns(entry.n)) drawsContent = true;
            check(!drawsContent && !game.IsUIInputAllowed(exposed.pointer),
                "minimized UIWindow descendants are excluded from drawing and input");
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
                "restoring a dragged minimized UIWindow keeps its moved position and each child's availability");

            click(center(maxButton));
            check(lower->IsMaximized() && same(lower->worldMinXY, game.worldMinXY)
                && same(lower->worldMaxXY, game.worldMaxXY),
                "the maximize button fills the UI viewport");
            root->Resize(2);
            check(same(lower->worldMinXY, game.worldMinXY) && same(lower->worldMaxXY, game.worldMaxXY),
                "maximized UIWindow bounds account for the UI root's scale");
            game.worldMinXY = { -480, -320 };
            game.worldMaxXY = { 480, 320 };
            game.windowSize = { 960, 640 };
            lower->RefreshLayout();
            check(same(lower->worldMinXY, game.worldMinXY) && same(lower->worldMaxXY, game.worldMaxXY),
                "maximized UIWindow follows a resized viewport");
            lower->Restore();
            check(same(lower->position, normalPosition) && same(lower->size, normalSize),
                "restoring a maximized UIWindow recovers the original local bounds");
            root->Resize(1);

            auto& view = lower->RefContent();
            view.InitContentSize(view.size + xx::XY{ 0, 500 });
            game.HandleMouseMove(center(view));
            game.BaseUpdate();
            auto scrollPosition = view.children[0]->position;
            auto modal = root->Make<xx::UIWindow>();
            modal->Init(600, { -160, -120 }, 0, { 320, 240 }, "Modal");
            modal->SetModal();
            check(modal->IsModal() && modal->IsMaximized()
                && same(modal->worldMinXY, game.worldMinXY) && same(modal->worldMaxXY, game.worldMaxXY)
                && !game.IsUIInputAllowed(exposed.pointer) && game.IsUIInputAllowed(modal.pointer),
                "a modal UIWindow fills the screen and restricts input to its descendants");
            auto oldCount = exposedClicks;
            click(center(*exposed));
            game.SetUIKeyboardHandler(xx::WeakFromThis((xx::MouseEventHandlerNode*)exposed.pointer));
            game.HandleMouseWheel(0, -1);
            game.BaseUpdate();
            check(exposedClicks == oldCount && game.uiKeyboardHandler.TryGetPointer() != exposed.pointer
                && same(view.children[0]->position, scrollPosition),
                "modal UIWindow blocks background clicks, keyboard focus and polled scrolling");
            modal->Minimize();
            check(!modal->IsMinimized(), "a modal UIWindow keeps its title and fullscreen content available");

            auto nested = root->Make<xx::UIWindow>();
            nested->Init(800, 0, 0, { 320, 240 }, "Nested modal");
            nested->Maximize();
            nested->SetModal();
            check(!game.IsUIInputAllowed(modal.pointer) && game.IsUIInputAllowed(nested.pointer)
                && minimumZ(minimumZ, *nested) > maximumZ(maximumZ, *modal),
                "an already maximized UIWindow becomes the foremost modal above an existing modal");
            nested->Close();
            check(!nested->parent && game.IsUIInputAllowed(modal.pointer)
                && !game.IsUIInputAllowed(exposed.pointer),
                "closing a nested modal UIWindow restores the previous modal scope");
            modal->Close();
            check(!modal->parent && game.IsUIInputAllowed(exposed.pointer),
                "closing the last modal UIWindow releases the background input scope");
            for (auto& button : game.mouse) button.Release();

            lower->BringToFront();
            game.SetUIKeyboardHandler(xx::WeakFromThis((xx::MouseEventHandlerNode*)exposed.pointer));
            int closeCalls{};
            lower->onClosed = [&] { ++closeCalls; };
            click(center(lower->RefCloseButton()));
            check(!lower->parent && closeCalls == 1 && !lower->Owns(game.uiKeyboardHandler.TryGetPointer())
                && !game.IsUIInputAllowed(exposed.pointer),
                "the close button detaches its UIWindow, calls onClosed and clears descendant keyboard focus");
            root->enabled = false;
            check(!game.IsUIInputAllowed(&upper->RefCloseButton()),
                "a disabled UIWindow ancestor blocks its otherwise enabled chrome buttons");
            root->Clear();
        }
        {
            game.uiHandler.Reset();
            game.SetUIKeyboardHandler({});
            for (auto& button : game.mouse) button.Release();
            game.wheelTimeouts.fill(game.time);
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto back = root->Make<xx::UIWindow>();
            back->Init(100, { -200, -160 }, 0, { 400, 320 }, "Back scroll");
            auto front = root->Make<xx::UIWindow>();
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
                "overlapping UIWindow scroll content grants hover only to the front view");
            auto beforeBack = backView.children[0]->position;
            auto beforeFront = frontView.children[0]->position;
            game.HandleMouseWheel(0, -1);
            game.BaseUpdate();
            check(same(backView.children[0]->position, beforeBack)
                && frontView.children[0]->position.y > beforeFront.y,
                "wheel scrolling changes only the front overflowing UIWindow's content");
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
