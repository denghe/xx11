#pragma once
#include "xx_ui_taskbar.h"

namespace taskbar_smoke {

    static_assert(xx::TaskBar::cTypeId != xx::ConsolePanel::cTypeId);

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
        game.defaultSkin = skin;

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
                && close(unmanaged->size.y, skin->window.titleHeight),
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
            auto tallerSkin = xx::MakeShared<Skin>(*skin);
            tallerSkin->taskBar.height = 80;
            bar->SetSkin(tallerSkin);
            game.BaseUpdate();
            auto area = bar->GetWorkAreaWorld();
            check(close(bar->worldSize.y, 80) && same(window->worldMinXY, area.first)
                && same(window->worldMaxXY, area.second)
                && close(window->worldMinXY.y, bar->worldMaxXY.y),
                "changing TaskBar skin height refreshes attached maximized Windows on automatic update");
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
                && close(window->size.y, skin->window.titleHeight),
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
        game.uiAutoUpdates.Clear();
        game.uiModalStack = std::move(previousModals);
        game.defaultSkin = std::move(previousSkin);
        game.worldMinXY = previousMin;
        game.worldMaxXY = previousMax;
        game.windowSize = previousSize;
        game.mousePos = previousMouse;
        game.delta = previousDelta;
        game.wheelTimeouts = previousWheelTimeouts;
    }
}
