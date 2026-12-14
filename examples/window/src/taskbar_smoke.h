#pragma once
#include "xx_ui_taskbar.h"

namespace taskbar_smoke {

    static_assert(xx::TaskBar::cTypeId != xx::ConsolePanel::cTypeId);

    struct CountingTaskBar : xx::TaskBar {
        int layouts{};
        void ApplyLayout() override {
            ++layouts;
            TaskBar::ApplyLayout();
        }

        bool StableUpdatesSkipLayout() {
            // FillTrans always rewrites worldSize, even for hidden buttons.
            // Mark only that cache field while exercising the automatic updates.
            std::vector<std::pair<xx::Shared<xx::Node>, xx::XY>> sizes;
            constexpr xx::XY marker{ -1, -1 };
            for (auto& button : children) {
                sizes.emplace_back(button, button->worldSize);
                button->worldSize = marker;
            }
            layouts = 0;
            for (int32_t i = 0; i < 5; ++i) Update();
            bool stable = layouts == 0 && sizes.size() == size_t(children.len);
            for (auto& [button, original] : sizes) {
                stable &= button->worldSize == marker;
                button->worldSize = original;
            }
            return stable;
        }
    };

    template<typename Check>
    void Run(xx::GameBase& game, Check&& check) {
        auto previousDefaults = std::exchange(game.uiDefaults, xx::UIDefaults{});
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
        auto& defaults = game.uiDefaults;
        auto font = xx::MakeShared<xx::BMFont>();
        font->charArray.fill({});
        font->fontSize = font->lineHeight = 24;
        for (char32_t c = 32; c < 127; ++c) font->charArray[c].xadvance = 12;
        defaults.font = font;

        auto close = [](float a, float b) { return std::abs(a - b) < 0.01f; };
        auto same = [&](xx::XY a, xx::XY b) { return close(a.x, b.x) && close(a.y, b.y); };
        auto center = [](xx::Node const& node) { return (node.worldMinXY + node.worldMaxXY) * 0.5f; };
        auto clearInput = [&] {
            game.uiHandler.Reset();
            game.SetUIKeyboardHandler({});
            for (auto& button : game.mouse) button.Release();
            game.wheelTimeouts.fill(game.time);
        };
        auto click = [&](xx::XY point) {
            clearInput();
            game.HandleMouseMove(point);
            game.BaseUpdate();
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.BaseUpdate();
        };
        auto clickTask = [&](xx::TaskBar& bar, xx::Window& window) {
            auto button = bar.FindButton(&window);
            if (!button) return false;
            click(center(*button));
            return true;
        };

        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            auto window = root->Make<xx::Window>();
            {
                auto taskCfg = defaults.taskBar;
                taskCfg.onStateChanged = [](xx::TaskBar& b, xx::UIState state) {
                    b.style.height = state == xx::UIState::Highlight ? 64.f : 48.f;
                };
                auto windowCfg = defaults.window;
                windowCfg.onStateChanged = [](xx::Window& w, xx::UIState state) {
                    w.RefTitle().txt.color = state == xx::UIState::Disabled ? 0xFF0000_rgb : 0xFFFFFF_rgb;
                };
                bar->Init(10000, taskCfg);
                window->Init(100, {}, {}, { 320, 200 }, "State", windowCfg);
            }
            bar->selected = true;
            window->SetEnabledRecursive(false);
            root->FillTransRecursive();
            check(bar->size.y == 64 && window->RefTitle().txt.color == 0xFF0000_rgb,
                "taskbar and window state callbacks survive their local defaults and run before layout");
            bar->selected = false;
            window->SetEnabledRecursive(true);
            root->FillTransRecursive();
            check(bar->size.y == 48 && window->RefTitle().txt.color == 0xFFFFFF_rgb,
                "taskbar and window restore their normal state");
        }

        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            auto first = root->Make<xx::Window>();
            first->Init(100, { -300, -160 }, 0, { 360, 300 }, "First task");
            first->SetTaskBar(bar);
            auto second = root->Make<xx::Window>();
            second->Init(300, { -150, -80 }, 0, { 360, 300 }, "Second task");
            second->SetTaskBar(bar);
            second->BringToFront();
            root->FillTransRecursive();
            auto normalPosition = first->position;
            auto normalAnchor = first->anchor;
            auto normalSize = first->size;
            auto firstButton = bar->FindButton(first.pointer);
            auto secondButton = bar->FindButton(second.pointer);
            check(bar->GetWindowCount() == 2 && firstButton && secondButton
                && first->parent.TryGetPointer() == root.pointer && second->parent.TryGetPointer() == root.pointer
                && !bar->Owns(first.pointer) && !bar->Owns(second.pointer),
                "TaskBar registers sibling Windows through weak links without reparenting them");
            check(same(bar->worldMinXY, game.worldMinXY) && close(bar->worldMaxXY.x, game.worldMaxXY.x)
                && firstButton && secondButton
                && bar->RefStartButton().worldMaxXY.x <= firstButton->worldMinXY.x
                && firstButton->worldMaxXY.x <= secondButton->worldMinXY.x,
                "TaskBar docks at the viewport bottom and aligns Start and running tasks to the left");
            auto previousActive = bar->GetActiveWindow();
            click(center(bar->RefStartButton()));
            check(bar->GetWindowCount() == 2 && bar->GetActiveWindow() == previousActive
                && !first->IsMinimized() && !second->IsMinimized(),
                "Start is a display placeholder and preserves the running Window states");
            check(clickTask(*bar, *first) && first->IsActive() && bar->GetActiveWindow() == first.pointer
                && first->z > second->z,
                "clicking an inactive task activates and raises its Window");
            check(clickTask(*bar, *first) && first->IsMinimized() && !first->visible
                && !first->IsVisible() && !game.IsUIInputAllowed(&first->RefCloseButton())
                && bar->GetWindowCount() == 2 && bar->FindButton(first.pointer),
                "clicking the active task hides the minimized Window and retains its task entry");
            xx::List<xx::ZNode> drawn;
            xx::FillZNodes(drawn, first.pointer, false);
            check(drawn.Empty(), "a Window minimized to TaskBar contributes no drawable nodes");
            check(clickTask(*bar, *first) && !first->IsMinimized() && first->visible
                && same(first->position, normalPosition) && same(first->anchor, normalAnchor)
                && same(first->size, normalSize) && first->IsActive(),
                "clicking a minimized task restores and activates the original normal Window bounds");

            first->SetTitle("Renamed task");
            xx::Frame icon;
            icon.uvRect = { 3, 4, 20, 18 };
            first->SetIcon(icon);
            firstButton = bar->FindButton(first.pointer);
            check(firstButton && firstButton->GetTitle() == "Renamed task"
                && firstButton->window.TryGetPointer() == first.pointer
                && firstButton->window->GetIcon().uvRect.data == icon.uvRect.data
                && bar->GetWindowCount() == 2,
                "an existing task reads title and icon updates from its Window without duplicate registration");
            first->SetTaskBar(bar);
            check(bar->GetWindowCount() == 2, "assigning the same TaskBar twice preserves one entry per Window");

            first->Maximize();
            auto workArea = bar->GetWorkAreaWorld();
            check(first->IsMaximized() && same(first->worldMinXY, workArea.first)
                && same(first->worldMaxXY, workArea.second)
                && close(first->worldMinXY.y, bar->worldMaxXY.y),
                "an attached maximized Window reserves the TaskBar height");
            check(clickTask(*bar, *first) && first->IsMinimized() && !first->visible
                && clickTask(*bar, *first) && first->IsMaximized() && first->visible
                && same(first->worldMinXY, workArea.first) && same(first->worldMaxXY, workArea.second),
                "minimizing and restoring a maximized task preserves its maximized state");
            root->Resize(1.5f);
            workArea = bar->GetWorkAreaWorld();
            check(same(bar->worldMinXY, game.worldMinXY)
                && close(bar->worldMaxXY.x, game.worldMaxXY.x)
                && same(first->worldMinXY, workArea.first) && same(first->worldMaxXY, workArea.second)
                && close(first->worldMinXY.y, bar->worldMaxXY.y),
                "scaled UI roots keep TaskBar docked and maximized Windows above it");
            game.worldMinXY = { -480, -320 };
            game.worldMaxXY = { 480, 320 };
            game.windowSize = { 960, 640 };
            root->Resize(1.5f);
            workArea = bar->GetWorkAreaWorld();
            check(same(bar->worldMinXY, game.worldMinXY)
                && close(bar->worldMaxXY.x, game.worldMaxXY.x)
                && same(first->worldMinXY, workArea.first) && same(first->worldMaxXY, workArea.second),
                "viewport resizing updates both TaskBar docking and the maximized work area");
            first->Restore();
            check(same(first->position, normalPosition) && same(first->size, normalSize),
                "restoring after TaskBar and viewport resizing preserves normal local Window bounds");
            root->Resize(1);

            auto unmanaged = root->Make<xx::Window>();
            unmanaged->Init(900, { 60, 20 }, 0, { 300, 200 }, "Standalone");
            unmanaged->BringToFront();
            check(!bar->GetActiveWindow(), "activating an unmanaged sibling clears the managed task's active state");
            unmanaged->Minimize();
            check(unmanaged->IsMinimized() && unmanaged->visible
                && close(unmanaged->size.y, defaults.window.titleHeight),
                "a Window without a TaskBar keeps the existing minimized title bar behavior");
            unmanaged->Close();

            first->BringToFront();
            auto modal = root->Make<xx::Window>();
            modal->Init(1100, { -100, -100 }, 0, { 300, 240 }, "Modal task");
            modal->SetTaskBar(bar);
            modal->SetModal(true);
            auto firstZ = first->z;
            clickTask(*bar, *first);
            clickTask(*bar, *modal);
            check(!first->IsMinimized() && first->z == firstZ && modal->IsModal()
                && !modal->IsMinimized() && !game.IsUIInputAllowed(bar->FindButton(first.pointer)),
                "a modal Window blocks TaskBar switching and minimization through routed clicks");
            modal->Close();
            bar->RefreshLayout();
            check(bar->GetWindowCount() == 2 && !bar->FindButton(modal.pointer)
                && game.IsUIInputAllowed(bar->FindButton(first.pointer)),
                "closing a retained modal Window removes its task and restores TaskBar input");

            auto underlying = root->Make<xx::Button>();
            underlying->Init(10, { game.worldMaxXY.x - 80, game.worldMinXY.y }, 0, { 80, 40 });
            int backgroundClicks{};
            underlying->onClicked = [&] { ++backgroundClicks; };
            click({ bar->worldMaxXY.x - 20, (bar->worldMinXY.y + bar->worldMaxXY.y) * .5f });
            check(backgroundClicks == 0, "empty TaskBar space consumes clicks before underlying controls");
            root->Clear();
        }

        game.windowSize = { 800, 600 };
        game.worldMinXY = { -400, -300 };
        game.worldMaxXY = { 400, 300 };
        clearInput();
        for (bool windowFirst : { true, false }) {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            xx::Shared<xx::Window> window;
            xx::Shared<xx::TaskBar> bar;
            if (windowFirst) window = root->Make<xx::Window>();
            bar = root->Make<xx::TaskBar>();
            bar->Init();
            if (!windowFirst) window = root->Make<xx::Window>();
            window->Init(100, { -250, -100 }, 0, { 380, 280 }, "Implicit teardown");
            window->SetTaskBar(bar);
            window->Minimize();
            auto weakWindow = xx::WeakFromThis(window.pointer);
            auto weakBar = xx::WeakFromThis(bar.pointer);
            window.Reset();
            bar.Reset();
            // Let the root destroy its children in their stored order, without Clear.
            root.Reset();
            check(!weakWindow && !weakBar,
                windowFirst ? "implicit root teardown safely destroys a minimized Window before its TaskBar"
                    : "implicit root teardown safely destroys TaskBar before its minimized Window");
        }

        for (bool windowFirst : { true, false }) {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            xx::Shared<xx::Window> window;
            xx::Shared<xx::TaskBar> bar;
            if (windowFirst) window = root->Make<xx::Window>();
            bar = root->Make<xx::TaskBar>();
            bar->Init();
            if (!windowFirst) window = root->Make<xx::Window>();
            window->Init(100, { -250, -100 }, 0, { 380, 280 }, "Maximized teardown");
            window->SetTaskBar(bar);
            window->Maximize();
            int resizeCalls{};
            window->onResized = [&] { ++resizeCalls; };
            auto weakWindow = xx::WeakFromThis(window.pointer);
            auto weakBar = xx::WeakFromThis(bar.pointer);
            window.Reset();
            bar.Reset();
            root.Reset();
            check(!weakWindow && !weakBar && resizeCalls == 0,
                windowFirst ? "implicit teardown does not call resize callbacks while destroying a maximized Window before TaskBar"
                    : "implicit teardown does not call resize callbacks while destroying TaskBar before its maximized Window");
        }

        clearInput();
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            auto window = root->Make<xx::Window>();
            window->Init(100, { -250, -100 }, 0, { 380, 280 }, "Live work area");
            window->SetTaskBar(bar);
            window->Maximize();
            game.BaseUpdate();
            auto taller = defaults.taskBar;
            taller.height = 80;
            bar->SetDefaults(taller);
            game.BaseUpdate();
            auto area = bar->GetWorkAreaWorld();
            check(close(bar->worldSize.y, 80) && same(window->worldMinXY, area.first)
                && same(window->worldMaxXY, area.second)
                && close(window->worldMinXY.y, bar->worldMaxXY.y),
                "changing TaskBar height refreshes attached maximized Windows on automatic update");
            bar->visible = false;
            game.BaseUpdate();
            check(same(window->worldMinXY, game.worldMinXY) && same(window->worldMaxXY, game.worldMaxXY),
                "hiding TaskBar releases its reserved work area on automatic update");
            bar->visible = true;
            game.BaseUpdate();
            int resizeCalls{};
            window->onResized = [&] { ++resizeCalls; };
            bar->SwapRemove();
            bar.Reset();
            check(!window->GetTaskBar() && resizeCalls == 0,
                "destroying TaskBar defers a surviving maximized Window's resize callback");
            game.BaseUpdate();
            check(resizeCalls == 1 && same(window->worldMinXY, game.worldMinXY)
                && same(window->worldMaxXY, game.worldMaxXY),
                "the surviving maximized Window expands to the viewport with one deferred resize callback");
            window->onResized = [] {};
            window->Close();
            root->Clear();
        }

        clearInput();
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            // Refresh order deliberately visits the Window before its TaskBar.
            auto window = root->Make<xx::Window>();
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            window->SetTaskBar(bar);
            window->Init(100, { -250, -100 }, { .3f, .7f }, { 380, 280 }, "Attached before Init");
            check(bar->GetWindowCount() == 1 && bar->FindButton(window.pointer),
                "a Window can configure its weak TaskBar before Init and register once initialized");
            auto highControl = window->MakeContent<xx::Button>();
            highControl->Init(1000000, { 10, 10 }, 0, { 40, 40 });
            highControl->onClicked = [] {};
            window->BringToFront();
            check(bar->z > highControl->z && bar->FindButton(window.pointer)->z > highControl->z,
                "raising a Window with a large content z range keeps TaskBar and task buttons above it");
            window->scale = { .8f, 1.2f };
            window->Maximize();
            root->Resize(2);
            auto workArea = bar->GetWorkAreaWorld();
            check(same(window->worldMinXY, workArea.first) && same(window->worldMaxXY, workArea.second)
                && close(window->worldMinXY.y, bar->worldMaxXY.y),
                "maximized work-area calculation uses the new root scale when Window refresh precedes TaskBar");
            root->Resize({ 90, -50 }, { 1.5f, .75f });
            workArea = bar->GetWorkAreaWorld();
            check(same(bar->worldMinXY, game.worldMinXY)
                && close(bar->worldMaxXY.x, game.worldMaxXY.x)
                && same(window->worldMinXY, workArea.first) && same(window->worldMaxXY, workArea.second)
                && close(window->worldMinXY.y, bar->worldMaxXY.y),
                "translated roots with unequal axis scales keep independent Window and TaskBar transforms aligned");
            window->Close();
            root->Clear();
        }

        clearInput();
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto firstBar = root->Make<xx::TaskBar>();
            firstBar->Init();
            auto secondBar = root->Make<xx::TaskBar>();
            secondBar->Init(11000);
            auto window = root->Make<xx::Window>();
            window->Init(100, { -250, -100 }, 0, { 380, 280 }, "Reassigned task");
            auto normalPosition = window->position;
            auto normalSize = window->size;
            window->SetTaskBar(firstBar);
            window->Minimize();
            window->SetTaskBar(secondBar);
            firstBar->RefreshLayout();
            secondBar->RefreshLayout();
            check(firstBar->GetWindowCount() == 0 && secondBar->GetWindowCount() == 1
                && !firstBar->FindButton(window.pointer) && secondBar->FindButton(window.pointer)
                && window->IsMinimized() && !window->visible,
                "reassigning a minimized Window moves its task between weak TaskBars and keeps it minimized");
            window->SetTaskBar({});
            check(secondBar->GetWindowCount() == 0 && window->IsMinimized() && window->visible
                && close(window->size.y, defaults.window.titleHeight),
                "detaching a minimized Window exposes its standalone title bar");
            window->Restore();
            check(same(window->position, normalPosition) && same(window->size, normalSize),
                "restoring after TaskBar reassignment and detachment recovers the original Window bounds");
            window->SetTaskBar(firstBar);
            window->Minimize();
            firstBar->SwapRemove();
            firstBar.Reset();
            game.BaseUpdate();
            window->RefreshLayout();
            check(!window->GetTaskBar() && window->IsMinimized() && window->visible,
                "destroying a TaskBar expires its weak association and exposes its minimized Window");
            window->Restore();
            window->SetTaskBar(secondBar);
            window->Minimize();
            secondBar->SwapRemove();
            game.BaseUpdate();
            check(!window->GetTaskBar() && window->visible && window->IsMinimized(),
                "a detached but retained TaskBar releases its Windows during automatic update");
            window->Close();
            root->Clear();
        }

        clearInput();
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            auto window = root->Make<xx::Window>();
            window->Init(100, { -250, -100 }, 0, { 380, 280 }, "Weak task");
            window->SetTaskBar(bar);
            auto weakWindow = xx::WeakFromThis(window.pointer);
            auto retainedTask = xx::WeakFromThis(bar->FindButton(window.pointer)).Lock();
            window->SwapRemove();
            window.Reset();
            bar->RefreshLayout();
            check(!weakWindow && bar->GetWindowCount() == 0 && !retainedTask->window,
                "TaskBar entries and retained task callbacks do not keep a detached Window alive");
            retainedTask->onClicked();
            check(bar->GetWindowCount() == 0, "a retained task callback safely ignores its destroyed Window");
            auto retainedWindow = root->Make<xx::Window>();
            retainedWindow->Init(100, { -250, -100 }, 0, { 380, 280 }, "Closed task");
            retainedWindow->SetTaskBar(bar);
            retainedWindow->Close();
            check(retainedWindow->IsClosed() && bar->GetWindowCount() == 0
                && !bar->FindButton(retainedWindow.pointer),
                "Close removes a task immediately even while the closed Window has external shared owners");
            root->Clear();
        }

        clearInput();
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            std::vector<xx::Shared<xx::Window>> windows;
            for (int32_t i = 0; i < 30; ++i) {
                auto window = root->Make<xx::Window>();
                window->Init(100 + i * 30, { -100, -100 }, 0, { 300, 200 }, std::format("Task {}", i));
                window->SetTaskBar(bar);
                windows.push_back(window);
            }
            windows.front()->BringToFront();
            root->FillTransRecursive();
            auto last = windows.back();
            auto lastButton = bar->FindButton(last.pointer);
            check(bar->GetWindowCount() == windows.size() && bar->RefNextButton().visible
                && bar->RefNextButton().enabled && lastButton && !lastButton->visible,
                "TaskBar overflow retains every running Window and exposes page navigation");
            auto startIndex = bar->GetFirstVisibleIndex();
            click(center(bar->RefNextButton()));
            check(bar->GetFirstVisibleIndex() > startIndex && bar->RefPreviousButton().enabled,
                "the next-page control exposes additional tasks through normal click routing");
            for (int32_t page = 0; page < 32 && bar->RefNextButton().enabled; ++page)
                click(center(bar->RefNextButton()));
            lastButton = bar->FindButton(last.pointer);
            check(lastButton && lastButton->visible && lastButton->worldMinXY.x >= bar->worldMinXY.x
                && lastButton->worldMaxXY.x <= bar->worldMaxXY.x,
                "overflow navigation makes the final running Window reachable inside the TaskBar bounds");
            check(clickTask(*bar, *last) && last->IsActive(),
                "an overflow task activates its Window after paging into view");
            for (auto& window : windows) window->Close();
            bar->RefreshLayout();
            check(bar->GetWindowCount() == 0 && !bar->RefNextButton().visible
                && !bar->RefPreviousButton().visible,
                "closing overflow Windows removes page controls along with the task entries");
            root->Clear();
        }

        clearInput();
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto barDefaults = defaults.taskBar;
            auto bar = root->Make<CountingTaskBar>();
            bar->Init(10000, barDefaults);
            std::vector<xx::Shared<xx::Window>> windows;
            for (int32_t i = 0; i < 40; ++i) {
                auto window = root->Make<xx::Window>();
                window->Init(100 + i * 30, { -100, -100 }, 0, { 300, 200 }, std::format("Cached task {}", i));
                window->SetTaskBar(bar);
                windows.push_back(window);
            }
            windows.front()->BringToFront();
            bar->Update();
            check(bar->StableUpdatesSkipLayout(),
                "unchanged TaskBar updates preserve every button transform without repeating layout");

            auto first = windows.front();
            auto firstButton = bar->FindButton(first.pointer);
            first->enabled = false;
            bar->Update();
            check(firstButton && !firstButton->enabled && bar->GetWindowCount() == windows.size(),
                "a direct Window enabled change updates its existing task on the next automatic update");
            first->enabled = true;
            first->visible = false;
            bar->Update();
            check(firstButton && firstButton->enabled && firstButton->visible
                && bar->GetWindowCount() == windows.size(),
                "hiding a Window directly preserves its task and does not leave stale disabled state");
            first->visible = true;
            bar->enabled = false;
            bar->alpha = .4f;
            bar->Update();
            check(firstButton && !firstButton->enabled && close(firstButton->alpha, .4f)
                && close(bar->RefStartButton().alpha, .4f),
                "direct TaskBar enabled and alpha changes reach the currently visible buttons");
            bar->enabled = true;
            bar->alpha = 1;
            bar->Update();

            auto unmanaged = root->Make<xx::Window>();
            unmanaged->Init(1000000, { -100, -100 }, 0, { 300, 200 }, "Unmanaged deep content");
            auto inner = unmanaged->MakeContent<xx::Node>();
            inner->Init(unmanaged->z + 10);
            auto deep = inner->Make<xx::Button>();
            deep->Init(2000000, {}, 0, { 20, 20 });
            bar->Update();
            check(bar->z > deep->z && firstButton && firstButton->z > deep->z,
                "TaskBar detects a newly added unmanaged sibling's deeply nested high-z content");
            deep->z = 3000000;
            bar->Update();
            check(bar->z > deep->z && firstButton && firstButton->z > deep->z,
                "direct deep content z changes invalidate TaskBar stacking without an explicit refresh");
            deep->z = bar->z;
            bar->Update();
            check(bar->z >= deep->z + 2 && firstButton && firstButton->z > deep->z,
                "a Window descendant raised to exactly the TaskBar z cannot tie its drawing or input priority");
            deep->z = bar->z - 1;
            bar->Update();
            check(bar->z >= deep->z + 2,
                "TaskBar retains its stacking gap when direct content changes leave only one z level of clearance");

            auto last = windows.back();
            last->BringToFront();
            bar->Update();
            auto lastButton = bar->FindButton(last.pointer);
            check(lastButton && lastButton->visible && bar->GetFirstVisibleIndex() > 0,
                "raising an off-page Window automatically exposes its task on the matching page");
            first->BringToFront();
            bar->Update();
            check(firstButton && firstButton->visible && bar->GetFirstVisibleIndex() == 0
                && lastButton && !lastButton->visible && !game.IsUIInputAllowed(lastButton),
                "raising a first-page Window hides the previous page and removes its task buttons from input");

            for (int32_t page = 0; page < 40 && bar->RefNextButton().enabled; ++page) bar->ScrollPage(1);
            auto lastPageStart = bar->GetFirstVisibleIndex();
            for (size_t i = lastPageStart; i < windows.size(); ++i) windows[i]->Close();
            bar->Update();
            auto survivor = lastPageStart ? bar->FindButton(windows[lastPageStart - 1].pointer) : nullptr;
            check(lastPageStart > 0 && bar->GetWindowCount() == lastPageStart
                && bar->GetFirstVisibleIndex() < lastPageStart && !bar->RefNextButton().enabled
                && survivor && survivor->visible && survivor->worldMaxXY.x <= bar->worldMaxXY.x,
                "deleting the entire final page clamps paging to reachable surviving tasks");

            auto count = bar->GetWindowCount();
            first->SwapRemove();
            bar->Update();
            check(bar->GetWindowCount() + 1 == count && !bar->FindButton(first.pointer),
                "automatic update prunes a directly detached Window even while a caller retains it");
            auto otherRoot = xx::MakeShared<xx::Node>();
            otherRoot->InitRoot(1);
            auto reparented = windows[1];
            auto oldButton = bar->FindButton(reparented.pointer);
            reparented->SwapRemove();
            otherRoot->Add(reparented);
            reparented->RefreshLayout();
            bar->Update();
            check(bar->GetWindowCount() + 1 == count && bar->FindButton(reparented.pointer) == oldButton,
                "reparenting a managed Window preserves its weak task association without duplicate buttons");
            auto expired = xx::WeakFromThis(windows[2].pointer);
            windows[2]->SwapRemove();
            windows[2].Reset();
            bar->Update();
            check(!expired && bar->GetWindowCount() + 2 == count,
                "destroying a detached Window removes its cached task on automatic update");

            barDefaults.height += 8;
            bar->Update();
            check(close(bar->worldSize.y, defaults.taskBar.height),
                "TaskBar retains its own geometry after the source defaults change");
            bar->style.height = barDefaults.height;
            bar->Update();
            check(close(bar->worldSize.y, barDefaults.height),
                "in-place TaskBar geometry changes invalidate its cached layout");
            bar->scale = { 1.1f, 1.5f };
            bar->Update();
            check(close(bar->worldSize.y, barDefaults.height * 1.5f)
                && close(bar->worldMaxXY.x, game.worldMaxXY.x),
                "a direct TaskBar scale change recomputes its docked bounds on update");
            game.worldMinXY = { -450, -320 };
            game.worldMaxXY = { 450, 320 };
            game.windowSize = { 900, 640 };
            bar->Update();
            check(same(bar->worldMinXY, game.worldMinXY) && close(bar->worldMaxXY.x, game.worldMaxXY.x),
                "viewport changes refresh cached TaskBar docking without requiring a root resize");
            check(bar->StableUpdatesSkipLayout(),
                "TaskBar returns to zero repeated layout after membership, paging and geometry changes settle");
            root->Clear();
            otherRoot->Clear();
            game.windowSize = { 800, 600 };
            game.worldMinXY = { -400, -300 };
            game.worldMaxXY = { 400, 300 };
        }

        clearInput();
        {
            using Edge = xx::TaskBar::DockEdge;
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            // Deliberately refresh the maximized Window before its TaskBar.
            auto window = root->Make<xx::Window>();
            auto bar = root->Make<xx::TaskBar>();
            check(bar->GetDockEdge() == Edge::Bottom, "TaskBar defaults to bottom docking");
            bar->SetDockEdge(Edge::Top);
            bar->Init();
            check(bar->GetDockEdge() == Edge::Top && close(bar->worldMaxXY.y, game.worldMaxXY.y),
                "TaskBar accepts a docking edge before Init");
            window->Init(100, { -250, -100 }, { .3f, .7f }, { 380, 280 }, "Four-edge work area");
            window->SetTaskBar(bar);
            auto normalPosition = window->position;
            auto normalSize = window->size;
            auto normalAnchor = window->anchor;
            window->scale = { .8f, 1.2f };
            bar->scale = { .8f, 1.2f };
            window->Maximize();
            for (auto edge : { Edge::Bottom, Edge::Top, Edge::Left, Edge::Right }) {
                root->Resize({ 90, -50 }, { 1.5f, .75f });
                bar->SetDockEdge(edge);
                auto vertical = edge == Edge::Left || edge == Edge::Right;
                auto thickness = defaults.taskBar.height * (vertical ? 1.5f * .8f : .75f * 1.2f);
                auto expectedMin = game.worldMinXY, expectedMax = game.worldMaxXY;
                auto barMin = game.worldMinXY, barMax = game.worldMaxXY;
                switch (edge) {
                case Edge::Bottom: expectedMin.y += thickness; barMax.y = expectedMin.y; break;
                case Edge::Top: expectedMax.y -= thickness; barMin.y = expectedMax.y; break;
                case Edge::Left: expectedMin.x += thickness; barMax.x = expectedMin.x; break;
                case Edge::Right: expectedMax.x -= thickness; barMin.x = expectedMax.x; break;
                }
                auto area = bar->GetWorkAreaWorld();
                check(bar->GetDockEdge() == edge && same(bar->worldMinXY, barMin) && same(bar->worldMaxXY, barMax)
                    && same(area.first, expectedMin) && same(area.second, expectedMax),
                    "each docking edge reserves exactly its scaled thickness and spans the viewport");
                check(window->IsMaximized() && same(window->worldMinXY, expectedMin)
                    && same(window->worldMaxXY, expectedMax),
                    "changing docking edge immediately moves an attached maximized Window into the new work area");
                auto button = bar->FindButton(window.pointer);
                check(button && (vertical ? bar->RefStartButton().worldMinXY.y >= button->worldMaxXY.y
                    : bar->RefStartButton().worldMaxXY.x <= button->worldMinXY.x),
                    "horizontal tasks follow Start to the right and vertical tasks follow Start downward");

                root->Resize({ -30, 70 }, { .9f, 1.25f });
                area = bar->GetWorkAreaWorld();
                check(same(window->worldMinXY, area.first) && same(window->worldMaxXY, area.second)
                    && close(vertical ? bar->worldSize.x : bar->worldSize.y,
                        defaults.taskBar.height * (vertical ? .9f * .8f : 1.25f * 1.2f)),
                    "all docking edges follow changed unequal root scales when the Window refreshes first");
            }
            window->Restore();
            check(same(window->position, normalPosition) && same(window->size, normalSize)
                && same(window->anchor, normalAnchor),
                "switching among all four edges preserves a maximized Window's original normal bounds");
            window->Close();
            root->Clear();
        }

        clearInput();
        for (auto edge : { xx::TaskBar::DockEdge::Left, xx::TaskBar::DockEdge::Right }) {
            game.windowSize = { 320, 180 };
            game.worldMinXY = { -160, -90 };
            game.worldMaxXY = { 160, 90 };
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->SetDockEdge(edge);
            bar->Init();
            std::vector<xx::Shared<xx::Window>> windows;
            for (int32_t i = 0; i < 12; ++i) {
                auto window = root->Make<xx::Window>();
                window->Init(100 + i * 30, { -100, -80 }, 0, { 300, 200 }, std::format("Vertical task {}", i));
                window->SetTaskBar(bar);
                windows.push_back(window);
            }
            windows.front()->BringToFront();
            root->FillTransRecursive();
            auto inside = [&](xx::Node const& node) {
                return node.worldMinXY.x >= bar->worldMinXY.x - .01f
                    && node.worldMaxXY.x <= bar->worldMaxXY.x + .01f
                    && node.worldMinXY.y >= bar->worldMinXY.y - .01f
                    && node.worldMaxXY.y <= bar->worldMaxXY.y + .01f;
            };
            check(bar->GetWindowCount() == windows.size() && bar->RefNextButton().visible
                && bar->RefPreviousButton().visible && inside(bar->RefStartButton())
                && inside(bar->RefNextButton()) && inside(bar->RefPreviousButton())
                && bar->RefStartButton().worldMinXY.y >= bar->RefPreviousButton().worldMaxXY.y,
                "short vertical TaskBars retain all tasks and fit Start and page controls in their bounds");
            auto startIndex = bar->GetFirstVisibleIndex();
            click(center(bar->RefNextButton()));
            check(bar->GetFirstVisibleIndex() > startIndex && bar->RefPreviousButton().enabled,
                "clicking a vertical next arrow pages downward through tasks");
            click(center(bar->RefPreviousButton()));
            check(bar->GetFirstVisibleIndex() == startIndex,
                "clicking a vertical previous arrow returns to the preceding task page");
            for (int32_t page = 0; page < 16 && bar->RefNextButton().enabled; ++page)
                click(center(bar->RefNextButton()));
            auto last = windows.back();
            auto lastButton = bar->FindButton(last.pointer);
            check(lastButton && lastButton->visible && inside(*lastButton)
                && lastButton->worldMinXY.y >= bar->RefNextButton().worldMaxXY.y,
                "vertical paging reaches the last task above the bottom page control");
            check(clickTask(*bar, *last) && last->IsActive()
                && clickTask(*bar, *last) && last->IsMinimized() && !last->visible
                && clickTask(*bar, *last) && last->IsActive() && !last->IsMinimized(),
                "vertical tasks activate, minimize and restore Windows through routed clicks");
            for (auto& window : windows) window->Close();
            root->Clear();
            clearInput();
        }

        {
            using Edge = xx::TaskBar::DockEdge;
            game.windowSize = { 32, 24 };
            game.worldMinXY = { -16, -12 };
            game.worldMaxXY = { 16, 12 };
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            for (auto edge : { Edge::Bottom, Edge::Top, Edge::Left, Edge::Right }) {
                bar->SetDockEdge(edge);
                auto area = bar->GetWorkAreaWorld();
                auto vertical = edge == Edge::Left || edge == Edge::Right;
                check(same(bar->worldMinXY, game.worldMinXY) && same(bar->worldMaxXY, game.worldMaxXY)
                    && area.first.x <= area.second.x && area.first.y <= area.second.y
                    && close(vertical ? area.first.x : area.first.y, vertical ? area.second.x : area.second.y),
                    "TaskBar clamps every edge's thickness to a viewport smaller than the configured height");
            }
            root->Clear();
        }

        clearInput();
        game.uiAutoUpdates.Clear();
        game.uiModalStack = std::move(previousModals);
        game.uiDefaults = std::move(previousDefaults);
        game.worldMinXY = previousMin;
        game.worldMaxXY = previousMax;
        game.windowSize = previousSize;
        game.mousePos = previousMouse;
        game.delta = previousDelta;
        game.wheelTimeouts = previousWheelTimeouts;
    }
}
