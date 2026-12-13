#pragma once

namespace hover_cache_smoke {

    struct UpdateNode : xx::Node {
        std::function<void()> action;
        int32_t Update() override { if (action) action(); return 0; }
    };

    // Keep the inherited typeId deliberately: the cache must check the dynamic type.
    struct DerivedView : xx::ScrollView {
        std::function<void()> action;
        int32_t Update() override { if (action) action(); return 0; }
        void OnKeyboardFocusLost() override { if (action) action(); }
    };

    struct LayoutNode : xx::Node {
        std::function<void()> action;
        void ApplyLayout() override {
            if (action) {
                auto once = std::move(action);
                action = {};
                once();
            }
        }
    };

    template<typename Check>
    void Run(xx::GameBase& game, Check&& check) {
        auto previousSkin = game.defaultSkin;
        auto previousMouse = game.mousePos;
        auto previousButtons = game.mouse;
        auto previousDelta = game.delta;
        auto previousCursor = game.uiCursor;
        auto previousHandler = game.uiHandler;
        auto previousKeyboard = game.uiKeyboardHandler;
        auto previousKeyboardRoot = game.uiKeyboardRoot;
        auto previousUpdates = std::move(game.uiAutoUpdates);
        auto previousModals = std::move(game.uiModalStack);
        auto previousResults = std::move(game.uiGrid.results);
        game.uiHandler.Reset();
        game.uiKeyboardHandler.Reset();
        game.uiKeyboardRoot.Reset();
        for (auto& button : game.mouse) button.Release();
        game.delta = 1.f / 60.f;
        // Keep this test away from any controls retained by the outer smoke.
        game.mousePos = { 2068, 2068 };

        auto skin = xx::MakeShared<xx::Skin>();
        xx::S9Cfg background;
        background.frame.uvRect = { 0, 0, 16, 16 };
        background.textureScale = 1;
        background.center = { 2, 2, 2, 2 };
        skin->scrollView.normal.background = background;
        skin->scrollView.normal.scrollBarTrack = skin->scrollView.normal.scrollBarThumb = background;
        skin->scrollView.normal.scrollBarWidth = skin->scrollView.normal.scrollBarHeight = 8;
        skin->scrollView.highlight = skin->scrollView.dark = skin->scrollView.normal;
        game.defaultSkin = skin;

        auto root = xx::MakeShared<xx::Node>();
        root->InitRoot(1);
        root->position = { 2048, 2048 };
        root->FillTrans();
        auto scope = root->Make<xx::Node>();
        scope->Init(0, {}, {}, 1, {});
        auto back = root->Make<xx::ScrollView>();
        back->Init(100, {}, {}, 1, { 80, 80 }, { 80, 80 });
        auto front = scope->Make<xx::ScrollView>();
        front->Init(200, {}, {}, 1, { 80, 80 }, { 80, 80 });
        auto mutation = root->Make<UpdateNode>();
        auto verification = root->Make<UpdateNode>();
        // A non-scroll keyboard handler prevents focus changes from invalidating a
        // stable sequence, so repeated exact ScrollView updates exercise reuse.
        auto neutral = root->Make<xx::MouseEventHandlerNode>();
        neutral->InitDerived<xx::MouseEventHandlerNode>(10, { 300, 200 }, {}, 1, { 20, 20 });
        game.SetUIKeyboardHandler(xx::WeakFromThis(neutral.pointer));
        game.uiGrid.results.Emplace(0x5a5a);
        game.uiGrid.results.Emplace(0x1234);

        auto enqueue = [&](xx::Node* node) { game.uiAutoUpdates.Emplace(xx::WeakFromThis(node)); };
        auto unchangedResults = [&] {
            return game.uiGrid.results.len == 2 && game.uiGrid.results[0] == 0x5a5a
                && game.uiGrid.results[1] == 0x1234;
        };
        auto stage = [&](std::function<void()> change, bool expectedFront, bool expectedBack, std::string_view name) {
            game.uiAutoUpdates.Clear();
            mutation->action = std::move(change);
            verification->action = [&] {
                check(front->hovered == expectedFront && back->hovered == expectedBack, name);
                check(unchangedResults(), "hover reuse preserves an existing grid query result");
            };
            // UpdateUI walks backwards. The first stable group populates a cache,
            // the custom update mutates the scene, then exact views run again.
            enqueue(verification.pointer);
            for (int i = 0; i < 3; ++i) { enqueue(back.pointer); enqueue(front.pointer); }
            enqueue(mutation.pointer);
            for (int i = 0; i < 3; ++i) { enqueue(back.pointer); enqueue(front.pointer); }
            game.UpdateUI();
            mutation->action = {};
            verification->action = {};
        };

        stage([] {}, true, false, "stable exact ScrollView updates preserve the top hit across repeated queries");
        stage([&] { front->position.x = 30; front->FillTransRecursive(); }, false, true,
            "a same-cell move changes hover within the current UI update");
        stage([&] { front->position.x = 256; front->FillTransRecursive(); }, false, true,
            "a cross-cell move changes hover within the current UI update");
        stage([&] { front->position = {}; front->FillTransRecursive(); }, true, false,
            "moving a view back under a stationary pointer restores hover immediately");
        stage([&] { front->z = 50; }, false, true,
            "a direct z assignment invalidates reuse across a custom update");
        stage([&] { front->z = 200; front->visible = false; }, false, true,
            "a direct visibility assignment reveals the lower view in the same update");
        stage([&] { front->visible = true; front->enabled = false; }, false, true,
            "a direct enabled assignment reveals the lower view in the same update");
        stage([&] { front->enabled = true; scope->visible = false; }, false, true,
            "hiding a view ancestor removes its descendants from hover");
        stage([&] { scope->visible = true; scope->enabled = false; }, false, true,
            "disabling a view ancestor removes its descendants from hover");
        stage([&] { scope->enabled = true; }, true, false,
            "restoring ancestor input state restores front hover without mouse movement");

        auto clip = root->Make<xx::Node>();
        clip->Init(0, { 50, 0 }, {}, 1, { 20, 80 });
        stage([&] { front->scissor = clip; }, false, true,
            "changing the scissor scope takes effect within the current update");
        stage([&] { clip->position.x = 0; clip->FillTransRecursive(); }, true, false,
            "moving a non-handler clip ancestor restores the clipped view hover");
        stage([&] { front->scissor.Reset(); }, true, false,
            "removing the scissor scope preserves the front hit");

        stage([&] {
            game.PushUIModal(xx::WeakFromThis(back.pointer));
            auto restricted = game.IsUIHoverAllowed(back.pointer) && !game.IsUIHoverAllowed(front.pointer);
            game.RemoveUIModal(back.pointer);
            check(restricted && game.IsUIHoverAllowed(front.pointer) && !game.IsUIHoverAllowed(back.pointer),
                "modal push and pop alter consecutive hover queries in one custom callback");
        }, true, false, "modal callbacks leave the restored top hit available to subsequent views");

        auto detached = xx::MakeShared<xx::Node>();
        detached->typeId = xx::Node::cTypeId;
        detached->Init(0, {}, {}, 1, {});
        stage([&] { front->SwapRemove(); detached->Add(front); front->FillTransRecursive(); }, false, true,
            "a still-live view reparented below a detached branch cannot retain cached hover");
        stage([&] { front->SwapRemove(); scope->Add(front); front->FillTransRecursive(); }, true, false,
            "reattaching a live view restores hover in the same UI update");

        xx::Shared<xx::MouseEventHandlerNode> blocker = root->Make<xx::MouseEventHandlerNode>();
        blocker->InitDerived<xx::MouseEventHandlerNode>(500, {}, {}, 1, { 80, 80 });
        auto destroyed = xx::WeakFromThis(blocker.pointer);
        stage([&] {
            blocker->SwapRemove();
            blocker.Reset();
            check(!destroyed, "removing the cached top hit permits its destruction");
        }, true, false, "destroying a top hit cannot leave a dangling hover cache");
        stage([&] {
            blocker = root->Make<xx::MouseEventHandlerNode>();
            blocker->InitDerived<xx::MouseEventHandlerNode>(500, {}, {}, 1, { 80, 80 });
        }, false, false, "a new handler reusing a grid slot replaces the preceding top hit");
        blocker->SwapRemove();
        blocker.Reset();

        auto callbackQueries = [&] {
            auto first = game.IsUIHoverAllowed(front.pointer) && !game.IsUIHoverAllowed(back.pointer);
            front->visible = false;
            auto hidden = game.IsUIHoverAllowed(back.pointer) && !game.IsUIHoverAllowed(front.pointer);
            front->visible = true;
            auto restored = game.IsUIHoverAllowed(front.pointer) && !game.IsUIHoverAllowed(back.pointer);
            return first && hidden && restored;
        };
        // Scrolling calls the content's ApplyLayout from an exact ScrollView::Update.
        front->InitContentSize({ 80, 160 });
        front->UpdateContentPosition({ 0, -40 });
        auto layout = front->MakeContent<LayoutNode>();
        layout->Init();
        auto scrollStage = [&](std::string_view name) {
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP].Press();
            stage([] {}, true, false, name);
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP].Release();
        };
        bool layoutCalled{}, layoutCorrect{};
        layout->action = [&] { layoutCalled = true; layoutCorrect = callbackQueries(); };
        scrollStage("custom layout leaves subsequent exact view updates correct");
        check(layoutCalled && layoutCorrect,
            "ApplyLayout callbacks can change visibility and query consecutive hover states immediately");

        bool nestedCalled{}, nestedCorrect{};
        layout->action = [&] {
            nestedCalled = true;
            auto outerUpdates = std::move(game.uiAutoUpdates);
            front->visible = false;
            enqueue(back.pointer);
            enqueue(front.pointer);
            enqueue(back.pointer);
            enqueue(front.pointer);
            game.UpdateUI();
            nestedCorrect = !front->hovered && back->hovered;
            game.uiAutoUpdates = std::move(outerUpdates);
            front->visible = true;
            nestedCorrect &= game.IsUIHoverAllowed(front.pointer) && !game.IsUIHoverAllowed(back.pointer);
        };
        scrollStage("a nested UI update cannot leak hover reuse into its caller");
        check(nestedCalled && nestedCorrect,
            "nested UI updates within ApplyLayout observe changes and restore the outer update safely");
        layout->SwapRemove();
        front->InitContentSize({ 80, 80 });

        auto focusSource = root->Make<DerivedView>();
        focusSource->Init(20, { 300, 240 }, {}, 1, { 40, 40 }, { 40, 40 });
        bool focusCalled{}, focusCorrect{};
        focusSource->action = [&] { focusCalled = true; focusCorrect = callbackQueries(); };
        game.SetUIKeyboardHandler(xx::WeakFromThis((xx::MouseEventHandlerNode*)focusSource.pointer));
        stage([] {}, true, false, "focus-lost callbacks leave subsequent exact view updates correct");
        check(focusCalled && focusCorrect,
            "OnKeyboardFocusLost callbacks observe direct visibility changes during exact view updates");
        focusSource->action = {};
        game.SetUIKeyboardHandler(xx::WeakFromThis(neutral.pointer));

        bool derivedCalled{}, derivedCorrect{};
        focusSource->action = [&] { derivedCalled = true; derivedCorrect = callbackQueries(); };
        game.uiAutoUpdates.Clear();
        enqueue(back.pointer);
        enqueue(front.pointer);
        enqueue(focusSource.pointer);
        enqueue(back.pointer);
        enqueue(front.pointer);
        game.UpdateUI();
        check(derivedCalled && derivedCorrect,
            "a derived ScrollView with inherited typeId executes arbitrary Update code without reuse");
        focusSource->action = {};

        // The empty-top result is valid too: these in-bounds views have no grid
        // entries, so both own the pointer when no input handler claims it.
        game.uiGrid.Remove(front->indexAtUiGrid);
        front->indexAtUiGrid = -1;
        game.uiGrid.Remove(back->indexAtUiGrid);
        back->indexAtUiGrid = -1;
        stage([] {}, true, true, "repeated exact view updates also reuse a valid empty top-hit result");
        front->FillTransRecursive();
        back->FillTransRecursive();
        game.mousePos = { 2108, 2108 };
        check(game.IsUIHoverAllowed(front.pointer) && !game.IsUIHoverAllowed(back.pointer),
            "queries outside UpdateUI observe fresh pointer and grid state");

        // Exercise invalidation inside an exact built-in Update, without a
        // custom mutation boundary clearing the cached top for us.
        game.mousePos = { 2068, 2068 };
        front->InitContentSize({ 80, 160 });
        front->UpdateContentPosition({ 0, -40 });
        front->z = 100;
        back->z = 200;
        auto movingHit = front->MakeContent<xx::MouseEventHandlerNode>();
        movingHit->InitDerived<xx::MouseEventHandlerNode>(300, { 10, 55 }, {}, 1, { 20, 10 });
        front->SetMouseWheelSpeed(60);
        game.uiAutoUpdates.Clear();
        enqueue(back.pointer); enqueue(front.pointer);
        game.UpdateUI();
        game.uiAutoUpdates.Clear();
        enqueue(back.pointer); enqueue(front.pointer);
        game.UpdateUI();
        check(front->hovered && !back->hovered,
            "a high-z content child warms a stable top hit for exact built-in updates");
        game.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP].Press();
        auto beforeWheel = front->children[0]->position;
        game.UpdateUI();
        game.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP].Release();
        check(front->children[0]->position != beforeWheel && back->hovered
            && game.IsUIHoverAllowed(back.pointer) && !game.IsUIHoverAllowed(front.pointer),
            "wheel movement inside an exact ScrollView invalidates its child hit before the next exact view");
        game.uiAutoUpdates.Clear();
        root->Clear();

        auto font = xx::MakeShared<xx::BMFont>();
        font->charArray.fill({});
        font->fontSize = font->lineHeight = 24;
        for (char32_t c = 32; c < 127; ++c) font->charArray[c].xadvance = 12;
        skin->font = font;
        auto windowRoot = xx::MakeShared<xx::Node>();
        windowRoot->InitRoot(1);
        windowRoot->position = { 2048, 2048 };
        windowRoot->FillTrans();
        auto lowerWindow = windowRoot->Make<xx::Window>();
        lowerWindow->Init(100, {}, {}, { 320, 240 }, "Hover lower");
        auto upperWindow = windowRoot->Make<xx::Window>();
        upperWindow->Init(300, {}, {}, { 320, 240 }, "Hover upper");
        auto& lowerView = lowerWindow->RefContent();
        auto& upperView = upperWindow->RefContent();
        game.mousePos = (upperView.worldMinXY + upperView.worldMaxXY) * .5f;
        // Retain a non-scroll handler so these views need not change focus.
        auto windowKeyboard = windowRoot->Make<xx::MouseEventHandlerNode>();
        windowKeyboard->InitDerived<xx::MouseEventHandlerNode>(1, { 400, 400 }, {}, 1, { 10, 10 });
        game.SetUIKeyboardHandler(xx::WeakFromThis(windowKeyboard.pointer));
        auto windowMutation = windowRoot->Make<UpdateNode>();
        auto windowStage = [&](std::function<void()> action, bool lowerHovered, bool upperHovered, std::string_view name) {
            game.uiAutoUpdates.Clear();
            windowMutation->action = std::move(action);
            enqueue(&lowerView); enqueue(&upperView);
            enqueue(windowMutation.pointer);
            enqueue(&lowerView); enqueue(&upperView);
            game.UpdateUI();
            check(lowerView.hovered == lowerHovered && upperView.hovered == upperHovered, name);
            windowMutation->action = {};
        };
        windowStage([&] { lowerWindow->BringToFront(); }, true, false,
            "BringToFront changes overlapping Window content hover in the same update");
        windowStage([&] { lowerWindow->Minimize(); }, false, true,
            "minimizing the front Window exposes the lower Window content immediately");
        windowStage([&] { lowerWindow->Restore(); }, true, false,
            "restoring a minimized Window restores front content hover immediately");
        windowStage([&] { lowerWindow->Close(); }, false, true,
            "closing the front Window removes its content from subsequent hover queries");
        game.uiAutoUpdates.Clear();
        windowRoot->Clear();

        game.uiAutoUpdates.Clear();
        game.uiKeyboardHandler.Reset();
        game.uiKeyboardRoot.Reset();
        root->Clear();
        game.defaultSkin = std::move(previousSkin);
        game.mousePos = previousMouse;
        game.mouse = previousButtons;
        game.delta = previousDelta;
        game.uiCursor = std::move(previousCursor);
        game.uiHandler = std::move(previousHandler);
        game.uiKeyboardHandler = std::move(previousKeyboard);
        game.uiKeyboardRoot = std::move(previousKeyboardRoot);
        game.uiAutoUpdates = std::move(previousUpdates);
        game.uiModalStack = std::move(previousModals);
        game.uiGrid.results = std::move(previousResults);
    }
}
