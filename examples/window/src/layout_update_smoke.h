#pragma once

namespace layout_update_smoke {

    struct Skin : xx::Skin {
        void OnFocus(xx::InteractionNode*) override {}
    };

    struct Probe : xx::Node {
        int updates{}, layouts{}, transforms{};
        std::function<void()> action;
        int32_t Update() override { ++updates; return 0; }
        void TransUpdate() override { ++transforms; }
        void UpdateLayout() override {
            ++layouts;
            if (action) { auto once = std::exchange(action, {}); once(); }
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
        auto previousLayouts = std::move(game.uiLayoutUpdates);
        auto previousModals = std::move(game.uiModalStack);
        auto previousResults = std::move(game.uiGrid.results);
        game.uiHandler.Reset();
        game.uiKeyboardHandler.Reset();
        game.uiKeyboardRoot.Reset();
        for (auto& button : game.mouse) button.Release();
        game.delta = 1.f / 60.f;
        game.mousePos = { 1100, 1100 };
        game.UpdateUILayout();
        check(game.uiLayoutUpdates.Empty(), "layout synchronization accepts an empty registry before any controls exist");

        auto skin = xx::MakeShared<Skin>();
        auto font = xx::MakeShared<xx::BMFont>();
        font->charArray.fill({});
        font->fontSize = font->lineHeight = 20;
        for (auto& glyph : font->charArray) {
            glyph.xadvance = 10;
            glyph.width = 8;
            glyph.height = 16;
        }
        skin->font = font;
        auto& cfg = skin->scrollView.normal;
        cfg.scrollBarWidth = cfg.scrollBarHeight = 8;
        for (auto* part : { &cfg.background, &cfg.scrollBarTrack, &cfg.scrollBarThumb }) {
            part->frame.uvRect = { 0, 0, 16, 16 };
            part->center = { 2, 2, 2, 2 };
            part->textureScale = 1;
        }
        skin->scrollView.highlight = skin->scrollView.dark = cfg;
        game.defaultSkin = skin;
        auto root = xx::MakeShared<xx::Node>();
        root->InitRoot(1);
        root->position = { 1024, 1024 };
        root->FillTrans();
        auto makeLog = [&] {
            auto view = root->Make<xx::LogView>();
            view->Init(100, {}, {}, 1, { 180, 60 });
            view->SetOverscan(0);
            return view;
        };
        auto entry = [&] {
            auto node = xx::MakeShared<xx::MouseEventHandlerNode>();
            node->typeId = xx::MouseEventHandlerNode::cTypeId;
            node->InitDerived<xx::MouseEventHandlerNode>(101, {}, {}, 1, { 100, 20 });
            return node;
        };
        auto registered = [&](xx::Node* node) {
            for (auto& slot : game.uiLayoutUpdates) if (slot.TryGetPointer() == node) return true;
            return false;
        };

        {
            auto view = makeLog();
            auto first = entry();
            view->Append(first);
            for (int i = 0; i < 8; ++i) {
                view->Append(entry());
                game.UpdateUI();
            }
            auto last = view->GetLogs().Last().node.As<xx::MouseEventHandlerNode>();
            check(view->AtEnd() && view->RefContent().children.len == 3
                && first->indexAtUiGrid == -1 && last->indexAtUiGrid != -1
                && view->RefScrollBar().visible,
                "frames without Draw attach new log rows, virtualize old rows and update the scrollbar");
            game.mousePos = last->trans()({ 20, 10 });
            check(game.IsUIHoverAllowed(last.pointer),
                "a newly appended log row is hit-testable without ever drawing it");
            view->ScrollToTop();
            game.UpdateUILayout();
            game.mousePos = first->trans()({ 20, 10 });
            check(first->indexAtUiGrid != -1 && last->indexAtUiGrid == -1
                && game.IsUIHoverAllowed(first.pointer)
                && !first->PosInArea(view->worldMinXY + xx::XY{ 20, -1 }),
                "scrolling without Draw updates row registration and preserves viewport clipping");

            auto pulse = root->Make<Probe>();
            pulse->TryRegisterAutoUpdate();
            pulse->TryRegisterLayoutUpdate();
            auto beforeOffset = view->GetScrollOffset();
            auto beforePosition = first->worldMinXY;
            auto beforeThumb = view->RefScrollBar().thumbOffset;
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Press();
            for (int i = 0; i < 4; ++i) game.UpdateUILayout();
            check(pulse->updates == 0 && pulse->layouts == 4
                && view->GetScrollOffset() == beforeOffset && first->worldMinXY == beforePosition
                && view->RefScrollBar().thumbOffset == beforeThumb,
                "repeated layout synchronization is idempotent and does not poll wheel input or run Update");
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Release();
            pulse->SwapRemove();

            auto modal = root->Make<xx::Node>();
            modal->Init(1000, { 300, 0 }, {}, 1, { 100, 100 });
            game.PushUIModal(modal);
            view->SetAutoScroll(true).ScrollToEnd().Append(entry());
            game.UpdateUI();
            auto newest = view->GetLogs().Last().node.As<xx::MouseEventHandlerNode>();
            check(!game.IsUIInputAllowed(view.pointer) && newest->parent
                && newest->indexAtUiGrid != -1 && view->RefScrollBar().visible,
                "modal input blocking does not defer pending log layout until Draw");
            game.RemoveUIModal(modal.pointer);
            modal->SwapRemove();
            view->SwapRemove();
        }

        {
            auto view = root->Make<xx::ScrollView>();
            view->Init(200, {}, {}, 1, { 120, 60 }, { 120, 180 });
            view->SetVerticalScrollBarEnabled();
            auto high = view->MakeContent<xx::MouseEventHandlerNode>();
            high->InitDerived<xx::MouseEventHandlerNode>(900, { 0, 120 }, {}, 1, { 120, 60 });
            game.UpdateUILayout();
            auto bar = view->scrollBars[1].Lock();
            check(!view->scrollBarsDirty && bar->z > high->z && bar->indexAtUiGrid != -1,
                "layout synchronization raises a ScrollView scrollbar above newly added high-z content");
            auto higher = view->MakeContent<xx::MouseEventHandlerNode>();
            higher->InitDerived<xx::MouseEventHandlerNode>(1900, { 0, 120 }, {}, 1, { 120, 60 });
            auto point = bar->trans()({ bar->size.x * .5f, bar->thumbOffset + bar->thumbLength * .5f });
            game.HandleMouseMove(point);
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            check(!view->scrollBarsDirty && bar->z > higher->z
                && game.uiHandler.TryGetPointer() == bar.pointer,
                "mouse dispatch synchronizes dirty scrollbar priority before choosing the pressed control");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.uiHandler.Reset();
            game.mousePos = view->trans()({ 20, 20 });
            view->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
            game.mousePos.y += 15;
            view->Update();
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Release();
            view->Update();
            auto coastingPosition = view->children[0]->position;
            for (int i = 0; i < 4; ++i) game.UpdateUILayout();
            check(view->children[0]->position == coastingPosition,
                "layout synchronization does not advance an active inertial scroll");
            view->Update();
            check(view->children[0]->position.y > coastingPosition.y,
                "an inertial scroll continues during Update on frames without Draw");
            view->SwapRemove();
        }

        {
            auto outer = makeLog();
            outer->SetAutoScroll(false);
            auto container = xx::MakeShared<xx::Node>();
            container->typeId = xx::Node::cTypeId;
            container->Init(101, {}, {}, 1, { 150, 60 });
            auto inner = container->Make<xx::ScrollView>();
            inner->Init(110, {}, {}, 1, { 100, 50 }, { 100, 150 });
            inner->SetVerticalScrollBarEnabled();
            outer->Append(container);
            for (int i = 0; i < 6; ++i) outer->Append(entry());
            game.UpdateUILayout();
            check(registered(inner.pointer) && inner->indexAtUiGrid != -1,
                "attaching a virtual log entry resumes its nested layout registration");
            outer->ScrollToEnd();
            inner->scrollBarsDirty = true;
            for (int i = 0; i < 3; ++i) game.UpdateUILayout();
            auto bar = inner->scrollBars[1].Lock();
            check(!registered(inner.pointer) && inner->indexAtUiGrid == -1
                && bar->indexAtUiGrid == -1 && inner->scrollBarsDirty,
                "layout passes cannot revive input handlers inside a virtualized offscreen entry");
            outer->ScrollToTop();
            game.UpdateUILayout();
            check(registered(inner.pointer) && inner->indexAtUiGrid != -1
                && bar->indexAtUiGrid != -1 && !inner->scrollBarsDirty,
                "scrolling a nested view back into range restores layout and hit testing without Draw");
            outer->SwapRemove();
        }

        {
            auto view = root->Make<xx::ScrollView>();
            view->Init(200, {}, {}, 1, { 120, 60 }, { 120, 180 });
            view->SetScissorEnabled(false);
            view->RefBackground().visible = false;
            auto probe = view->MakeContent<Probe>();
            probe->Init(201, {}, {}, 1, { 100, 20 });
            auto transforms = probe->transforms;
            view->Draw();
            check(view->scrollBarsDirty && probe->transforms == transforms,
                "ScrollView Draw leaves pending layout and transform callbacks for the update phase");
            view->SwapRemove();

            auto log = makeLog();
            auto pending = xx::MakeShared<Probe>();
            pending->typeId = xx::Node::cTypeId;
            pending->Init(101, {}, {}, 1, { 100, 20 });
            log->Append(pending);
            transforms = pending->transforms;
            log->Draw(); // Dirty logs return before entering a scissor or touching the renderer.
            check(!pending->parent && pending->transforms == transforms,
                "LogView Draw does not attach dirty rows or invoke their layout callbacks");
            game.UpdateUILayout();
            check(pending->parent && pending->transforms > transforms,
                "the independent layout phase attaches rows left pending by LogView Draw");
            log->SwapRemove();
        }

        {
            auto oldConsoleSkin = game.defaultConsoleSkin;
            auto oldSolid = game.uiTextInputRect;
            auto oldScale = game.scale;
            auto oldSize = game.size;
            auto oldWorldMin = game.worldMinXY;
            auto oldWorldMax = game.worldMaxXY;
            game.defaultConsoleSkin = skin;
            game.uiTextInputRect = xx::Frame(xx::MakeShared<xx::GLTexture>(), 0, 0, 1, 1);
            game.scale = 1;
            game.size = { 800, 600 };
            game.worldMinXY = { -400, -300 };
            game.worldMaxXY = { 400, 300 };
            auto console = xx::MakeShared<xx::Console>();
            console->Write("before show\n");
            console->Update();
            console->Show();
            console->Update();
            auto input = game.GetUIKeyboardHandler();
            auto consoleRoot = input ? input->parent.Lock() : xx::Shared<xx::Node>{};
            auto logs = consoleRoot ? consoleRoot->FindFirstType<xx::LogView>() : nullptr;
            check(input && dynamic_cast<xx::ConsoleInput*>(input.pointer) && consoleRoot
                && logs && logs->GetLogCount() == 1 && !logs->RefContent().children.Empty()
                && input->indexAtUiGrid != -1 && input->focused,
                "Console Update consumes hidden output, builds layout and focuses input without Draw");
            console->Write("second line\n");
            console->Update();
            auto oldWidth = logs ? logs->size.x : 0.f;
            game.size.x += 120;
            console->OnResize();
            console->Update();
            check(logs && logs->GetLogCount() == 2 && logs->size.x > oldWidth
                && !logs->RefContent().children.Empty() && game.GetUIKeyboardHandler() == input,
                "Console Update appends output and applies resize layout without drawing");
            console->Hide();
            game.uiHandler.Reset();
            game.uiKeyboardHandler.Reset();
            game.uiKeyboardRoot.Reset();
            input.Reset();
            consoleRoot.Reset();
            console.Reset();
            game.defaultConsoleSkin = std::move(oldConsoleSkin);
            game.uiTextInputRect = std::move(oldSolid);
            game.scale = oldScale;
            game.size = oldSize;
            game.worldMinXY = oldWorldMin;
            game.worldMaxXY = oldWorldMax;
        }

        // Isolate callback mutation tests from the already retired view registrations.
        game.uiAutoUpdates.Clear();
        game.uiLayoutUpdates.Clear();
        {
            auto parent = root->Make<Probe>();
            auto child = parent->Make<Probe>();
            parent->TryRegisterLayoutUpdate();
            child->TryRegisterLayoutUpdate();
            parent->action = [&] {
                for (auto& slot : game.uiLayoutUpdates) {
                    if (slot.TryGetPointer() == child.pointer) slot.Reset();
                }
            };
            game.UpdateUILayout();
            check(parent->layouts == 1 && child->layouts == 0 && !registered(child.pointer),
                "a parent layout can suspend a later snapshot slot before its callback runs");
            parent->SwapRemove();
        }
        game.uiLayoutUpdates.Clear();
        {
            auto replacing = root->Make<Probe>();
            auto replacement = root->Make<Probe>();
            replacing->TryRegisterLayoutUpdate();
            replacing->action = [&] {
                game.UpdateUILayout();
                game.uiLayoutUpdates.Clear();
                replacement->TryRegisterLayoutUpdate();
            };
            game.UpdateUILayout();
            check(replacing->layouts == 1 && registered(replacement.pointer),
                "a layout callback can reenter synchronization and replace its registry safely");
            auto before = replacement->layouts;
            game.UpdateUILayout();
            check(replacement->layouts == before + 1,
                "a replacement layout registration remains scheduled for the following pass");
        }

        game.uiHandler.Reset();
        game.uiKeyboardHandler.Reset();
        game.uiKeyboardRoot.Reset();
        root->Clear();
        root.Reset();
        game.uiAutoUpdates.Clear();
        game.uiLayoutUpdates.Clear();
        game.uiModalStack.Clear();
        game.uiGrid.results.Clear();
        game.defaultSkin = std::move(previousSkin);
        game.mousePos = previousMouse;
        game.mouse = previousButtons;
        game.delta = previousDelta;
        game.uiCursor = std::move(previousCursor);
        game.uiHandler = std::move(previousHandler);
        game.uiKeyboardHandler = std::move(previousKeyboard);
        game.uiKeyboardRoot = std::move(previousKeyboardRoot);
        game.uiAutoUpdates = std::move(previousUpdates);
        game.uiLayoutUpdates = std::move(previousLayouts);
        game.uiModalStack = std::move(previousModals);
        game.uiGrid.results = std::move(previousResults);
    }
}
