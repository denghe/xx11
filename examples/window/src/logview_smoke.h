#pragma once
#include "scene_ui_helpers.h"

namespace logview_smoke {

    struct Pulse : xx::Node {
        static constexpr uint32_t cTypeId{ 0x00000031 };
        int updates{};
        int32_t Update() override { ++updates; return 0; }
    };

    struct Reentrant : xx::Node {
        static constexpr uint32_t cTypeId{ 0x00000041 };
        std::function<void()> onTransform;
        void TransUpdate() override {
            if (onTransform) {
                auto callback = std::exchange(onTransform, {});
                callback();
            }
        }
    };

    struct ReplacingUpdate : xx::Node {
        static constexpr uint32_t cTypeId{ 0x00000051 };
        std::function<void()> onUpdate;
        int32_t Update() override { onUpdate(); return 1; }
    };

    template<typename Check>
    void Run(xx::GameBase& game, Check&& check) {
        auto previousDefaults = std::exchange(game.uiDefaults, xx::UIDefaults{});
        auto previousMin = game.worldMinXY;
        auto previousMax = game.worldMaxXY;
        auto previousWindowSize = game.windowSize;
        auto previousMousePos = game.mousePos;
        auto previousDelta = game.delta;
        game.uiHandler.Reset();
        game.uiAutoUpdates.Clear();
        for (auto& state : game.mouse) state.Release();
        game.worldMinXY = { -400, -300 };
        game.worldMaxXY = { 400, 300 };
        game.windowSize = { 800, 600 };
        game.delta = 1.f / 60.f;

        auto& defaults = game.uiDefaults;
        auto font = xx::MakeShared<xx::BMFont>();
        font->charArray.fill({});
        font->fontSize = font->lineHeight = 20;
        for (auto& glyph : font->charArray) {
            glyph.xadvance = 10;
            glyph.width = 8;
            glyph.height = 16;
        }
        defaults.font = font;
        auto& cfg = defaults.scrollView;
        cfg.scrollBarWidth = 12;
        cfg.scrollBarVerticalAlpha = 1;
        for (auto* part : { &cfg.background, &cfg.scrollBarTrack, &cfg.scrollBarThumb }) {
            part->frame.uvRect = { 0, 0, 16, 16 };
            part->center = { 2, 2, 2, 2 };
            part->textureScale = 1;
            part->color = 0xFFFFFF_rgb;
        }
        auto root = xx::MakeShared<xx::Node>();
        root->InitRoot(1);
        auto makeView = [&](xx::XY size, int32_t maximum = xx::LogView::cDefaultMaxLogs) {
            auto view = root->Make<xx::LogView>();
            view->Init(50000, { -250, -120 }, 0, 1, size, maximum);
            view->SetOverscan(0);
            return view;
        };
        auto entry = [&](float height, int32_t tag = 0) {
            auto node = xx::MakeShared<xx::Node>();
            node->typeId = xx::Node::cTypeId;
            node->Init(tag, {}, {}, 1, { 100, height });
            return node;
        };
        auto closeTo = [](double a, double b) { return std::abs(a - b) < 0.001; };
        auto registered = [&](xx::Node* node) {
            for (auto& item : game.uiAutoUpdates) if (item.TryGetPointer() == node) return true;
            return false;
        };

        {
            auto view = makeView({ 180, 100 });
            auto first = entry(10, 0);
            auto weakFirst = xx::WeakFromThis(first.pointer);
            view->Append(std::move(first));
            // More than twice the default limit exercises FIFO ring wrap as well
            // as trimming, without making rendering or transforms walk history.
            constexpr int32_t total = 220005;
            for (int32_t i = 1; i < total; ++i) view->Append(entry(10, i));
            view->Refresh();
            check(view->GetMaxLogs() == 100000 && view->GetLogCount() == 100000
                && !weakFirst && view->GetLogs()[0].node->z == total - 100000
                && view->GetLogs().Last().node->z == total - 1
                && closeTo(view->GetContentHeight(), 1000000),
                "LogView retains the newest 100000 entries in FIFO order across queue wrap");
            check(view->AtEnd() && view->RefContent().children.len >= 10
                && view->RefContent().children.len <= 12,
                "LogView follows appended logs while keeping only viewport entries attached");
            view->ScrollTo(123456.25);
            auto& visible = view->RefContent().children;
            check(visible.len >= 10 && visible.len <= 12
                && closeTo(view->GetScrollOffset(), 123456.25)
                && visible[0]->z >= total - 100000 + 12344
                && visible[0]->z <= total - 100000 + 12345,
                "LogView locates an arbitrary viewport directly inside a large queue");
            view->SetOverscan(25);
            view->Refresh();
            check(view->RefContent().children.len >= 14 && view->RefContent().children.len <= 18,
                "LogView overscan attaches a bounded margin around the visible range");
            view->SetMaxLogs(3);
            view->Refresh();
            check(view->GetLogCount() == 3 && view->GetLogs()[0].node->z == total - 3
                && closeTo(view->GetContentHeight(), 30)
                && closeTo(view->GetScrollOffset(), 0) && !view->RefScrollBar().visible,
                "LogView shrinking the history limit trims oldest entries and clamps scrolling");
            view->ClearLogs();
            view->Refresh();
            check(view->GetLogs().Empty() && view->RefContent().children.Empty()
                && closeTo(view->GetContentHeight(), 0) && closeTo(view->GetScrollOffset(), 0),
                "LogView clearing releases history and visible entries");
            view->SwapRemove();
        }

        {
            auto view = makeView({ 180, 25 }, 4);
            view->SetAutoScroll(false);
            for (int32_t i = 0; i < 4; ++i) view->Append(entry(float((i + 1) * 10), i));
            view->ScrollTo(35.5);
            auto retained = view->GetLogs()[2].node;
            auto worldTop = retained->worldMaxXY.y;
            view->Append(entry(50, 4));
            view->Refresh();
            check(view->GetLogs()[0].node->z == 1 && closeTo(view->GetScrollOffset(), 25.5)
                && closeTo(retained->worldMaxXY.y, worldTop)
                && closeTo(view->GetContentHeight(), 140),
                "LogView eviction preserves the viewed history position with variable entry heights");
            view->SetAutoScroll(true).ScrollToEnd();
            view->Append(entry(60, 5));
            view->Refresh();
            check(view->AtEnd(), "LogView appends continue following when already at the end");
            view->ScrollToTop();
            view->Append(entry(70, 6));
            view->Refresh();
            check(!view->AtEnd() && closeTo(view->GetScrollOffset(), 0),
                "LogView reading older history suspends automatic following");
            view->size.y = 500;
            view->FillTransRecursive();
            view->Refresh();
            check(closeTo(view->GetScrollOffset(), 0) && !view->RefScrollBar().visible
                && view->RefContent().children.len == 4,
                "LogView viewport resize refreshes visibility and scrollbar without changing entries");
            view->SwapRemove();
        }

        {
            auto view = makeView({ 180, 50 }, 4);
            view->SetAutoScroll(false);
            view->Append(entry(1000000000.f));
            auto marker = entry(20);
            view->Append(marker).Append(entry(30)).Append(entry(40));
            view->ScrollTo(1000000012.25);
            check(closeTo(view->GetScrollOffset(), 1000000012.25)
                && std::abs(marker->worldMaxXY.y - view->worldMaxXY.y) < 20
                && marker->worldSize.y == 20,
                "LogView keeps visible transforms precise after very large accumulated heights");
            view->SwapRemove();
        }

        {
            auto view = makeView({ 72, 100 });
            view->SetFont(font);
            view->Text("AAAAAAAAAAAA", 20);
            view->Append([&](xx::Layouter& layout) {
                xx::Frame icon;
                icon.uvRect = { 0, 0, 12, 12 };
                layout.Image(icon, { 12, 12 });
                auto node = layout.target->Make<xx::Node>();
                node->Init(50001, {}, {}, 1, { 20, 30 });
                layout.Append(*node);
                layout.Text("AAAAA", 20).EndLine();
                layout.Text(U"AA", 20);
            });
            view->Refresh();
            auto& text = *view->GetLogs()[0].node;
            auto& mixed = *view->GetLogs()[1].node;
            check(text.children.len >= 2 && text.size.y >= 40
                && mixed.children.len >= 3 && mixed.size.y >= 50,
                "LogView uses Layouter for wrapped text and mixed content in individual queue entries");
            auto previousHeight = text.size.y;
            view->size.x = 180;
            view->FillTransRecursive();
            view->Refresh();
            check(text.size.y == previousHeight,
                "LogView viewport width changes preserve the measured size of existing entries");
            view->SwapRemove();
            auto narrow = makeView({ 17, 100 });
            narrow->Text("AA", 20);
            narrow->Refresh();
            check(narrow->GetLogCount() == 1 && narrow->GetLogs()[0].node->children.len >= 1
                && narrow->GetLogs()[0].node->size.y > 0,
                "LogView text wrapping makes progress when a first glyph exceeds the content width");
            narrow->SwapRemove();
        }

        {
            auto view = makeView({ 180, 100 });
            view->SetAutoScroll(false);
            auto row = entry(30);
            auto style = defaults.labelButton;
            style.background = cfg.background;
            style.paddings = { 5, 5, 5, 5 };
            defaults.checkBox.onStateChanged = [](xx::CheckBox& box, xx::UIState state) {
                box.SetColorplus(state == xx::UIState::Highlight ? 2.f : 1.f);
            };
            auto button = scene_ui::CheckBoxRow(*row, 50001, {}, {}, { 100, 30 }, false, "AAAAA", style);
            auto& caption = button->At<xx::Label>(1);
            defaults.checkBox.onStateChanged = nullptr;
            int clicks{};
            button->onClicked = [&] { ++clicks; };
            auto pulse = row->Make<Pulse>();
            pulse->InitDerived<Pulse>(50001, {}, {}, 1, { 10, 10 });
            pulse->TryRegisterAutoUpdate();
            view->Append(row).Append(entry(1000));
            view->Refresh();
            check(button->parent.TryGetPointer() == row.pointer && button->indexAtUiGrid != -1
                && registered(pulse.pointer) && button->scissor.TryGetPointer() == view.pointer,
                "LogView attaches visible interactive descendants with clipping and automatic updates");
            button->SetFocus();
            button->pressedInScissor = true;
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
            view->ScrollToEnd();
            auto pulseCount = pulse->updates;
            game.BaseUpdate();
            check(button->indexAtUiGrid == -1 && !registered(pulse.pointer)
                && pulse->updates == pulseCount && !button->focused && !button->pressedInScissor
                && game.uiHandler.TryGetPointer() != button.pointer,
                "LogView detaching a row suspends input and updates and releases pressed capture");
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Release();
            view->ScrollToTop();
            game.HandleMouseMove(button->trans()({ 50, 15 }));
            game.BaseUpdate();
            check(!button->RefCheckMark().PosInArea(game.mousePos) && caption.PosInArea(game.mousePos)
                && button->RefCheckMark().colorplus == 2.f && caption.txt.colorplus == 2.f
                && button->At<xx::Scale9>(2).s9.colorplus == 2.f,
                "hovering the caption highlights the entire checkbox row with its original style");
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            check(!button->value && !clicks, "the clipped checkbox waits for release");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.BaseUpdate();
            check(button->indexAtUiGrid != -1 && registered(pulse.pointer)
                && pulse->updates > pulseCount && clicks == 1 && button->value,
                "LogView returning to a row resumes updates and permits clicking the checkbox caption");
            view->SetInertiaEnabled(false);
            auto beforeDrag = view->GetScrollOffset();
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            auto captured = game.uiHandler.TryGetPointer() == button.pointer && button->pressedInScissor;
            game.HandleMouseMove(game.mousePos + xx::XY{ 0, 8 });
            view->Update();
            auto transferred = game.uiHandler.TryGetPointer() == view.pointer;
            check(captured && transferred && closeTo(view->GetScrollOffset() - beforeDrag, 8),
                std::format("LogView takes over a button drag including the initial movement (from {} to {})",
                    beforeDrag, view->GetScrollOffset()));
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            view->Update();
            check(!game.uiHandler && !button->pressedInScissor && clicks == 1 && button->value,
                "releasing the LogView drag does not toggle the checkbox");
            view->ScrollToTop();
            root->enabled = false;
            view->Update();
            check(button->indexAtUiGrid == -1 && !registered(pulse.pointer),
                "LogView ancestor disabling without transform refresh suspends rows on update");
            root->enabled = true;
            view->Update();
            check(button->indexAtUiGrid != -1 && registered(pulse.pointer),
                "LogView ancestor re-enabling without transform refresh resumes visible rows");
            root->visible = false;
            view->ScrollToEnd();
            check(button->indexAtUiGrid == -1 && !registered(pulse.pointer)
                && row->parent.TryGetPointer() == &view->RefContent(),
                "LogView hidden scrolling suspends the existing window until its ancestor is shown");
            root->visible = true;
            view->Update();
            check(!row->parent && view->AtEnd(),
                "LogView showing an ancestor applies a scroll requested while hidden");
            view->ScrollToTop();
            struct State { xx::Shared<xx::Node> node; bool visible, enabled; };
            std::vector<State> states;
            auto snapshot = [&](auto&& self, xx::Node& node) -> void {
                states.push_back({ xx::SharedFromThis(&node), node.visible, node.enabled });
                for (auto& child : node.children) self(self, *child);
            };
            snapshot(snapshot, *root);
            root->SetVisibleRecursive(false);
            root->SetEnabledRecursive(false);
            root->FillTransRecursive();
            view->Update();
            check(button->indexAtUiGrid == -1 && !registered(pulse.pointer),
                "LogView recursive gallery hiding leaves visible input and updates suspended");
            view->ScrollToEnd();
            for (auto& state : states) {
                state.node->visible = state.visible;
                state.node->enabled = state.enabled;
            }
            root->FillTransRecursive();
            view->Update();
            bool historyFlags = row->visible && row->enabled && button->visible && button->enabled
                && pulse->visible && pulse->enabled;
            for (int32_t i = 0; i < view->GetLogCount(); ++i) {
                historyFlags = historyFlags && view->GetLogs()[i].node->visible
                    && view->GetLogs()[i].node->enabled;
            }
            check(historyFlags && view->AtEnd(),
                "LogView gallery snapshot restoration preserves flags for attached and queued history");
            view->ScrollToEnd();
            view->SetMaxLogs(1);
            view->Refresh();
            check(!row->parent && button->indexAtUiGrid == -1 && !registered(pulse.pointer),
                "LogView evicting externally retained rows leaves their input and updates suspended");
            view->SwapRemove();
        }

        {
            auto view = makeView({ 180, 100 });
            view->scale = { 1.25f, 1.5f };
            view->FillTransRecursive();
            for (int i = 0; i < 50; ++i) view->Append(entry(20));
            view->ScrollToTop();
            auto& bar = view->RefScrollBar();
            check(bar.visible && bar.indexAtUiGrid != -1 && bar.thumbLength > 0
                && bar.thumbLength < bar.size.y,
                "LogView displays an interactive vertical scrollbar when history overflows");
            game.uiHandler.Reset();
            game.HandleMouseMove(bar.trans()({ bar.size.x * 0.5f, bar.thumbOffset + bar.thumbLength * 0.5f }));
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            view->Update();
            auto captured = game.uiHandler.TryGetPointer() == &bar && bar.dragging;
            game.HandleMouseMove(bar.trans()({ -50, -100 }));
            view->Update();
            check(captured && view->AtEnd(),
                "LogView scrollbar thumb captures and clamps dragging outside the track");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            view->Update();
            check(!bar.dragging && game.uiHandler.TryGetPointer() != &bar,
                "LogView scrollbar releases capture after dragging");
            view->ScrollToTop();
            game.HandleMouseMove(view->trans()({ 40, 50 }));
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Press();
            view->Update();
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Release();
            auto firstWheel = view->GetScrollOffset();
            view->ScrollToTop().SetMouseWheelSpeed(2);
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Press();
            view->Update();
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Release();
            check(firstWheel > 0 && closeTo(view->GetScrollOffset(), firstWheel * 2),
                "LogView wheel scrolling respects its speed multiplier under parent scaling");
            view->SetMouseWheelSpeed(0);
            auto stoppedAt = view->GetScrollOffset();
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Press();
            view->Update();
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Release();
            check(closeTo(stoppedAt, view->GetScrollOffset()),
                "LogView zero wheel multiplier stops wheel scrolling");
            auto oldBar = xx::WeakFromThis(&bar).Lock();
            oldBar->dragging = true;
            oldBar->SetToUIHandler(true);
            view->Init(50000, { -250, -120 }, 0, 1, { 180, 100 });
            check(!oldBar->dragging && game.uiHandler.TryGetPointer() != oldBar.pointer
                && oldBar->indexAtUiGrid == -1 && !oldBar->parent && view->GetLogCount() == 0,
                "LogView reinitialization detaches a retained old scrollbar and releases its input capture");
            view->Append(entry(1000));
            view->Refresh();
            auto survivingBar = xx::WeakFromThis(&view->RefScrollBar()).Lock();
            survivingBar->dragging = true;
            survivingBar->SetToUIHandler(true);
            auto weakView = xx::WeakFromThis(view.pointer);
            view->SwapRemove();
            view.Reset();
            check(!weakView && !survivingBar->dragging && !survivingBar->parent
                && survivingBar->indexAtUiGrid == -1
                && game.uiHandler.TryGetPointer() != survivingBar.pointer,
                "LogView destruction releases scrollbar registration and capture even when the bar remains owned");
        }

        {
            auto view = makeView({ 180, 100 });
            auto other = makeView({ 180, 100 });
            other->position.x += 220;
            other->FillTransRecursive();
            for (int32_t i = 0; i < 50; ++i) {
                view->Append(entry(20, i));
                other->Append(entry(20, i));
            }
            view->Refresh();
            other->Refresh();

            game.uiHandler.Reset();
            view->ScrollToTop();
            game.HandleMouseMove(view->trans()({ 40, 50 }));
            view->Update();
            game.HandleKey(GLFW_KEY_PAGE_DOWN, GLFW_PRESS, 0);
            auto hoverPage = closeTo(view->GetScrollOffset(), view->size.y);
            game.HandleKey(GLFW_KEY_PAGE_UP, GLFW_PRESS, 0);
            auto hoverPageBack = closeTo(view->GetScrollOffset(), 0);
            game.HandleMouseMove(other->trans()({ 40, 50 }));
            other->Update();
            game.HandleKey(GLFW_KEY_END, GLFW_PRESS, 0);
            auto hoverSwitch = closeTo(view->GetScrollOffset(), 0) && other->AtEnd();
            game.HandleMouseMove(view->trans()({ 40, 50 }));
            view->Update();
            view->ScrollToTop();
            auto textInput = root->Make<xx::TextInput>();
            textInput->Init(50002, { 500, -120 }, 0, { 120, 40 }, 18);
            textInput->SetFocus();
            view->Update();
            auto textInputKeepsFocus = game.GetUIKeyboardHandler().pointer == textInput.pointer && textInput->focused;
            game.HandleKey(GLFW_KEY_PAGE_DOWN, GLFW_PRESS, 0);
            auto textInputProtected = textInputKeepsFocus && closeTo(view->GetScrollOffset(), 0);
            game.SetUIKeyboardHandler({});
            textInput->SwapRemove();
            view->Update();
            view->ScrollToTop();

            view->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Press();
            game.delta = 0.05f;
            game.mousePos += xx::XY{ 0, 10 };
            view->Update();
            game.mousePos += xx::XY{ 0, 10 };
            view->Update();
            auto afterDrag = view->GetScrollOffset();
            game.mouse[GLFW_MOUSE_BUTTON_LEFT].Release();
            view->Update();
            auto afterRelease = view->GetScrollOffset();
            game.delta = 0.05f;
            view->Update();
            auto afterCoast = view->GetScrollOffset();
            auto coastWorks = afterDrag > 0 && afterRelease >= afterDrag && afterCoast > afterRelease;

            view->ScrollToTop();
            game.HandleKey(GLFW_KEY_PAGE_DOWN, GLFW_PRESS, 0);
            auto pageDown = closeTo(view->GetScrollOffset(), view->size.y);
            game.HandleKey(GLFW_KEY_PAGE_UP, GLFW_PRESS, 0);
            auto pageUp = closeTo(view->GetScrollOffset(), 0);
            game.HandleKey(GLFW_KEY_END, GLFW_PRESS, 0);
            auto atEnd = view->AtEnd();
            game.HandleKey(GLFW_KEY_HOME, GLFW_PRESS, 0);
            auto atHome = closeTo(view->GetScrollOffset(), 0);

            game.uiHandler.Reset();
            game.HandleMouseMove(other->trans()({ 40, 50 }));
            other->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleKey(GLFW_KEY_END, GLFW_PRESS, 0);
            auto exclusive = closeTo(view->GetScrollOffset(), 0) && other->AtEnd();
            check(coastWorks && pageDown && pageUp && atEnd && atHome && exclusive,
                "LogView drag inertia and page/edge keys work only on the hovered view");

            game.SetUIKeyboardHandler({});
            game.uiHandler.Reset();
            view->SwapRemove();
            other->SwapRemove();
            check(hoverPage && hoverPageBack && hoverSwitch && textInputProtected,
                "LogView shortcuts follow hover without a click and preserve TextInput keyboard focus");
        }

        {
            auto original = defaults.scrollView;
            cfg.scrollBarColorplus = 0.8f;
            cfg.onLogStateChanged = [](xx::LogView& view, xx::UIState state) {
                using enum xx::UIState;
                auto& background = view.RefBackground().s9;
                view.barWidth = state == Disabled ? 8.f : state == Highlight ? 24.f : 12.f;
                background.color = state == Disabled ? 0x0000FF_rgb : state == Highlight ? 0x00FF00_rgb : 0xFFFFFF_rgb;
                background.colorplus = state == Disabled ? 0.25f : state == Highlight ? 1.4f : 1.f;
            };
            cfg.onBarStateChanged = [](xx::ScrollBarBase& bar, xx::UIState state) {
                bar.SetColorplus(state == xx::UIState::Disabled ? 0.375f : 1.f);
            };

            auto view = makeView({ 180, 100 });
            cfg = original;
            for (int32_t i = 0; i < 20; ++i) view->Append(entry(20, i));
            view->Refresh();
            auto& bar = view->RefScrollBar();
            auto normalApplied = closeTo(view->RefContent().size.x, 168)
                && closeTo(bar.size.x, 12) && closeTo(view->RefBackground().s9.colorplus, 1.0);

            game.HandleMouseMove(view->trans()({ 40, 50 }));
            view->Update();
            auto highlightApplied = view->hovered && closeTo(view->RefContent().size.x, 156)
                && closeTo(bar.size.x, 24) && view->RefBackground().s9.color == 0x00FF00_rgb
                && closeTo(view->RefBackground().s9.colorplus, 1.4);

            game.HandleMouseMove(view->trans()({ 300, 300 }));
            view->Update();
            view->SetEnabledRecursive(false);
            view->Update();
            auto disabledApplied = !view->enabled && closeTo(view->RefContent().size.x, 172)
                && closeTo(bar.size.x, 8) && view->RefBackground().s9.color == 0x0000FF_rgb
                && closeTo(view->RefBackground().s9.colorplus, 0.25)
                && closeTo(bar.RefTrack().s9.colorplus, 0.3);
            view->SetEnabledRecursive(true);
            view->Update();
            auto normalRestored = view->enabled && closeTo(view->RefContent().size.x, 168)
                && closeTo(bar.size.x, 12) && view->RefBackground().s9.color == original.background.color;
            check(normalApplied && highlightApplied && disabledApplied && normalRestored,
                "LogView refreshes background, viewport width and scrollbar appearance across hover and disable states");

            view->SetDefaults(original);
            view->SwapRemove();
        }

        {
            auto view = makeView({ 180, 100 });
            auto makeReentrant = [&] {
                auto node = xx::MakeShared<Reentrant>();
                node->typeId = Reentrant::cTypeId;
                node->InitDerived<Reentrant>(50001, {}, {}, 1, { 100, 20 });
                return node;
            };
            auto clearing = makeReentrant();
            view->Append(clearing);
            clearing->onTransform = [&] { view->ClearLogs(); };
            view->Refresh();
            view->Refresh();
            check(view->GetLogCount() == 0 && view->RefContent().children.Empty()
                && !clearing->parent,
                "LogView tolerates an entry transform callback clearing the log during refresh");
            auto reinitializing = makeReentrant();
            view->Append(reinitializing);
            reinitializing->onTransform = [&] {
                view->Init(50000, { -250, -120 }, 0, 1, { 180, 100 });
            };
            view->Refresh();
            view->Refresh();
            check(view->children.len == 3 && view->GetLogCount() == 0
                && view->RefContent().children.Empty() && !reinitializing->parent,
                "LogView tolerates reinitialization from an entry transform callback");
            auto appending = makeReentrant();
            view->SetAutoScroll(false).Append(appending);
            appending->onTransform = [&] {
                for (int32_t i = 0; i < 64; ++i) view->Append(entry(10, i));
            };
            view->Refresh();
            view->Refresh();
            check(view->GetLogCount() == 65 && view->GetLogs().Last().node->z == 63
                && view->RefContent().children.len >= 8 && view->RefContent().children.len <= 11
                && appending->parent.TryGetPointer() == &view->RefContent(),
                "LogView tolerates queue growth from an entry transform callback during refresh");
            view->SwapRemove();
        }

        {
            game.uiAutoUpdates.Clear();
            auto view = makeView({ 180, 100 });
            auto baseline = game.uiAutoUpdates.len;
            for (int32_t i = 0; i < 1000; ++i) {
                auto node = xx::MakeShared<Pulse>();
                node->typeId = Pulse::cTypeId;
                node->InitDerived<Pulse>(50001, {}, {}, 1, { 100, 10 });
                node->TryRegisterAutoUpdate();
                view->Append(std::move(node));
            }
            check(game.uiAutoUpdates.len <= baseline + 1 && view->GetLogCount() == 1000,
                "LogView batched appends reuse suspended update slots instead of growing the frame registry");
            view->SwapRemove();
        }

        {
            game.uiAutoUpdates.Clear();
            auto replacement = xx::MakeShared<Pulse>();
            replacement->typeId = Pulse::cTypeId;
            replacement->InitDerived<Pulse>();
            auto replacing = xx::MakeShared<ReplacingUpdate>();
            replacing->typeId = ReplacingUpdate::cTypeId;
            replacing->InitDerived<ReplacingUpdate>();
            replacing->onUpdate = [&] {
                for (auto& slot : game.uiAutoUpdates) {
                    if (slot.TryGetPointer() == replacing.pointer) {
                        slot.Reset();
                        break;
                    }
                }
                replacement->TryRegisterAutoUpdate();
            };
            replacing->TryRegisterAutoUpdate();
            game.BaseUpdate();
            check(registered(replacement.pointer) && !registered(replacing.pointer),
                "UI automatic update replacement survives when the previous callback returns unregister");
            auto updates = replacement->updates;
            game.BaseUpdate();
            check(replacement->updates > updates,
                "UI automatic update replacement runs on the next frame");
        }

        root->Clear();
        root.Reset();
        game.uiHandler.Reset();
        game.uiAutoUpdates.Clear();
        for (auto& state : game.mouse) state.Release();
        game.uiDefaults = std::move(previousDefaults);
        game.worldMinXY = previousMin;
        game.worldMaxXY = previousMax;
        game.windowSize = previousWindowSize;
        game.mousePos = previousMousePos;
        game.delta = previousDelta;
    }
}
