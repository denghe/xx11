#pragma once

namespace window_smoke {

    struct CountingWindow : xx::Window {
        int layouts{};
        void ApplyLayout() override {
            ++layouts;
            Window::ApplyLayout();
        }
    };

    struct ScissorShader : xx::Shader {
        int ends{};
        void Begin() override {}
        void End() override { ++ends; }
    };

    struct ScissorDrawNode : xx::Node {
        xx::List<int32_t>* order{};
        xx::Shader* shader{};
        int32_t id{};
        void Draw() override {
            order->Add(id);
            xx::GameBase::instance->shader = shader;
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
        xx::S9Cfg background;
        background.frame.uvRect = { 0, 0, 16, 16 };
        background.textureScale = 1;
        background.center = { 2, 2, 2, 2 };
        defaults.scrollView.background = background;
        defaults.scrollView.scrollBarTrack = defaults.scrollView.scrollBarThumb = background;
        defaults.scrollView.scrollBarWidth = defaults.scrollView.scrollBarHeight = 8;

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
        auto maximumZ = [&](auto&& self, xx::Node const& node) -> int64_t {
            auto result = node.z;
            for (auto const& child : node.children) result = std::max(result, self(self, *child));
            return result;
        };
        auto minimumZ = [&](auto&& self, xx::Node const& node) -> int64_t {
            auto result = node.z;
            for (auto const& child : node.children) result = std::min(result, self(self, *child));
            return result;
        };

        constexpr int64_t wideZ = int64_t{ 1 } << 40;
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto branch = root->Make<xx::Node>();
            branch->Init(1, { -350, 220 }, 0, 1, { 60, 40 });
            auto button = branch->Make<xx::Button>();
            button->Init(2, {}, 0, branch->size);
            button->escHandler = true;
            int clicks{};
            button->onClicked = [&] { ++clicks; };
            auto point = center(*button);
            branch->culled = true;
            click(point);
            xx::List<xx::ZNode> drawn;
            xx::FillZNodes(drawn, root.pointer);
            check(drawn.Empty() && branch->visible && !branch->IsVisible() && !clicks
                && !game.IsUIInputAllowed(button.pointer) && !root->FindTopESCHandler(),
                "culling a Node excludes its branch from drawing, clicks and ESC without changing visibility");
            branch->culled = false;
            click(point);
            xx::FillZNodes(drawn, root.pointer);
            check(drawn.len == 2 && clicks == 1 && game.IsUIInputAllowed(button.pointer)
                && root->FindTopESCHandler() == button.pointer,
                "clearing the culling flag restores the same nodes and callbacks");
            if (!button->focused) button->SetFocus();
            button->pressedInScissor = true;
            game.SetUIKeyboardHandler(button);
            branch->culled = true;
            game.UpdateUILayout();
            check(!game.uiHandler && !game.uiKeyboardHandler && !button->pressedInScissor && !button->focused,
                "culling an ancestor cancels pointer capture, pending clicks and keyboard focus");
            root->Clear();
        }

        auto makeWindow = [](xx::Node& parent, int64_t z) {
            auto w = parent.Make<xx::Window>();
            w->Init(z, { -300, -120 }, 0, { 320, 240 }, "Limit");
            return w;
        };
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            for (int i = 0; i < 101; ++i) makeWindow(*root, wideZ + i * 16);
            auto drawnWindows = [&] {
                game.UpdateUILayout();
                xx::List<xx::ZNode> drawn;
                xx::FillZNodes(drawn, root.pointer);
                int count{};
                for (auto const& item : drawn) if (item.n->IsBaseOf<xx::Window>()) ++count;
                return count;
            };
            check(root->GetWindowLimit() == 100 && drawnWindows() == 100
                && root->At<xx::Window>(0).culled && !root->At<xx::Window>(1).culled,
                "the default limit draws the highest 100 of 101 standalone Windows");
            root->SetWindowLimit(2);
            check(drawnWindows() == 2 && !root->At<xx::Window>(99).culled && !root->At<xx::Window>(100).culled,
                "reducing the limit culls older Windows without removing their nodes");
            root->SetWindowLimit(0);
            check(root->GetWindowLimit() == 0 && drawnWindows() == 101,
                "a zero limit restores all eligible Windows");
            root->Clear();
        }
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            root->SetWindowLimit(1);
            auto first = makeWindow(*root, 100);
            auto second = makeWindow(*root, 100);
            auto otherRoot = xx::MakeShared<xx::Node>();
            otherRoot->InitRoot(1);
            auto unrelated = makeWindow(*otherRoot, -wideZ);
            game.UpdateUILayout();
            check(first->culled && !second->culled && !unrelated->culled && otherRoot->GetWindowLimit() == 100
                && first->visible && !game.IsUIInputAllowed(&first->RefCloseButton())
                && root->FindTopESCHandler() == second.pointer,
                "equal z favors the later sibling and another UI root keeps its own limit");
            auto scope = first->MakeContent<xx::Node>();
            scope->Init(500);
            game.PushUIModal(scope);
            game.UpdateUILayout();
            check(!first->culled && !second->culled && game.IsUIInputAllowed(scope.pointer)
                && !game.IsUIInputAllowed(second.pointer),
                "a nested modal scope keeps its containing Window shown and blocks background input");
            game.RemoveUIModal(scope.pointer);
            game.UpdateUILayout();
            check(first->culled && game.IsUIInputAllowed(second.pointer),
                "closing a nested modal scope returns its Window to the ordinary limit");
            first->z = 200;
            game.UpdateUILayout();
            check(!first->culled && second->culled, "direct z edits update Window priority before Draw");
            first->visible = false;
            game.UpdateUILayout();
            check(!first->visible && !second->culled, "a hidden Window frees its slot");
            auto third = makeWindow(*root, 300);
            game.UpdateUILayout();
            check(!first->visible && second->culled && !third->culled,
                "adding a Window respects existing visibility and recomputes the limit");
            second->visible = false;
            root->SetWindowLimit(0);
            game.UpdateUILayout();
            check(!second->visible && !second->culled && !game.IsUIInputAllowed(second.pointer),
                "turning off the limit preserves a manual hide made while the Window was culled");
            root->SetWindowLimit(1);
            second->visible = true;
            third->Close();
            game.UpdateUILayout();
            check(!first->visible && !second->culled && !third->parent,
                "closing a Window restores the next eligible sibling without showing hidden Windows");
            first->visible = true;
            game.UpdateUILayout();
            check(!first->culled && second->culled, "showing a Window restores its original priority");
            first->Minimize();
            game.UpdateUILayout();
            check(first->IsMinimized() && first->IsVisible() && !second->culled,
                "a minimized standalone title remains visible outside the Window limit");
            first->Restore();
            game.UpdateUILayout();
            check(!first->culled && second->culled, "a restored standalone Window consumes a slot again");
            second->SwapRemove();
            otherRoot->Add(second);
            second->RefreshLayout();
            game.UpdateUILayout();
            check(!first->culled && !second->culled && !unrelated->culled,
                "reparenting a culled Window applies the destination limit");
            root->Clear();
            otherRoot->Clear();
        }

        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            root->SetWindowLimit(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            auto first = makeWindow(*root, 100);
            first->SetTaskBar(bar);
            auto second = makeWindow(*root, 300);
            second->SetTaskBar(bar);
            root->FillTransRecursive();
            game.UpdateUILayout();
            auto task = bar->FindButton(first.pointer);
            check(first->culled && !first->IsMinimized() && bar->GetWindowCount() == 2
                && task && game.IsUIInputAllowed(task),
                "a culled Window retains its state and clickable task");
            if (task) click(center(*task));
            check(!first->culled && first->IsActive() && second->culled && first->z > second->z,
                "a task click raises a culled Window and frees the previous top slot");
            first->Minimize();
            game.UpdateUILayout();
            check(!first->visible && !second->culled && bar->GetWindowCount() == 2,
                "minimizing to the task bar frees a slot and preserves both tasks");
            first->Restore();
            game.UpdateUILayout();
            auto modal = makeWindow(*root, 500);
            modal->SetModal();
            game.UpdateUILayout();
            check(!modal->culled && game.IsUIInputAllowed(modal.pointer) && !game.IsUIInputAllowed(first.pointer)
                && !first->culled && second->culled,
                "a modal Window blocks input while leaving the regular Window limit intact");
            modal->Close();
            game.UpdateUILayout();
            auto title = first->trans()({ 20, first->size.y - 12 });
            game.HandleMouseMove(title);
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            second->z = first->z + 100;
            game.UpdateUILayout();
            check(game.uiHandler.TryGetPointer() == first.pointer && !first->culled && !second->culled,
                "a dragged Window keeps capture outside the limit when a sibling overtakes it");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            game.UpdateUILayout();
            check(first->culled && !second->culled && game.uiHandler.TryGetPointer() != first.pointer,
                "ending a drag returns the Window to ordinary z priority");
            root->Clear();
        }

        for (auto baseZ : { -wideZ, wideZ }) {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto lower = root->Make<xx::Node>();
            lower->Init(baseZ);
            lower->escHandler = true;
            auto upper = root->Make<xx::LabelButton>();
            upper->Init(baseZ + 8, {}, {}, 18, "64-bit z");
            upper->escHandler = true;
            check(lower->z == baseZ && upper->z == baseZ + 8
                && upper->RefText().z == baseZ + 9 && upper->RefBackground().z == baseZ + 8,
                "Node and styled controls preserve positive and negative z values outside the int32 range");
            check(root->FindTopESCHandler() == upper.pointer,
                "ESC handler selection preserves priority outside the int32 range");
            upper->enabled = false;
            check(root->FindTopESCHandler() == lower.pointer,
                "ESC handler lookup retains a full-width z when the higher handler is disabled");
            root->Clear();
        }
        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto lowest = root->Make<xx::Node>();
            lowest->Init(std::numeric_limits<int64_t>::min());
            lowest->escHandler = true;
            check(root->FindTopESCHandler() == lowest.pointer,
                "an ESC handler at INT64_MIN remains eligible");
            auto higher = root->Make<xx::Node>();
            higher->Init(std::numeric_limits<int64_t>::min() + 1);
            higher->escHandler = true;
            check(root->FindTopESCHandler() == higher.pointer,
                "ESC priority still selects the higher handler next to INT64_MIN");
            root->Clear();
        }

        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            auto lower = root->Make<CountingWindow>();
            lower->Init(-wideZ, { -300, -180 }, 0, { 360, 300 }, "Raise only this tree");
            lower->SetTaskBar(bar);
            auto lowContent = lower->MakeContent<xx::Node>();
            lowContent->Init(-wideZ - 5);
            auto ownContent = lowContent->Make<xx::Node>();
            ownContent->Init(-wideZ + 40);
            auto upper = root->Make<CountingWindow>();
            upper->Init(wideZ + 300, { -120, -60 }, 0, { 360, 300 }, "Leave this tree alone");
            auto highContent = upper->MakeContent<xx::Node>();
            highContent->Init(wideZ + 2000);
            int unrelatedResizes{};
            upper->onResized = [&] { ++unrelatedResizes; };
            auto upperZ = upper->z;
            auto lowerLowOffset = lowContent->z - lower->z;
            auto lowerHighOffset = ownContent->z - lower->z;
            upper->layouts = 0;
            lower->BringToFront();
            check(minimumZ(minimumZ, *lower) > maximumZ(maximumZ, *upper)
                && lowContent->z - lower->z == lowerLowOffset
                && ownContent->z - lower->z == lowerHighOffset,
                "raising a Window moves its complete custom z range above every sibling without interleaving descendants");
            check(upper->z == upperZ && highContent->z == wideZ + 2000 && unrelatedResizes == 0
                && upper->layouts == 0,
                "raising one Window preserves unrelated Window z values and skips their layout and resize callbacks");
            bar->Update();
            auto taskButton = bar->FindButton(lower.pointer);
            check(bar->z > maximumZ(maximumZ, *lower) && taskButton && taskButton->z > bar->z,
                "TaskBar and task buttons remain above Window subtrees raised beyond the int32 range");
            auto raisedZ = lower->z;
            lower->layouts = upper->layouts = 0;
            for (int32_t i = 0; i < 8; ++i) lower->BringToFront();
            check(lower->z == raisedZ && lower->layouts == 0 && upper->layouts == 0 && unrelatedResizes == 0,
                "repeatedly raising an already frontmost Window neither increases z nor repeats Window layout");
            lower->layouts = 0;
            upper->BringToFront();
            check(minimumZ(minimumZ, *upper) > maximumZ(maximumZ, *lower)
                && lower->z == raisedZ && lower->layouts == 0,
                "switching back raises only the selected Window while retaining the other subtree's stacking range");
            upper->onResized = [] {};
            root->Clear();
        }

        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            auto lower = root->Make<xx::Window>();
            lower->Init(100, { -300, -180 }, 0, { 360, 300 }, "Overflow raise");
            lower->SetTaskBar(bar);
            auto middle = root->Make<xx::Window>();
            middle->Init(300, { -200, -140 }, 0, { 360, 300 }, "Overflow middle");
            auto upper = root->Make<xx::Window>();
            upper->Init(500, { -100, -100 }, 0, { 360, 300 }, "Overflow upper");
            auto extreme = upper->MakeContent<xx::Node>();
            extreme->Init(std::numeric_limits<int64_t>::max() - 8);
            auto extremeOffset = uint64_t(extreme->z) - uint64_t(upper->z);
            lower->BringToFront();
            bar->Update();
            check(minimumZ(minimumZ, *upper) > maximumZ(maximumZ, *middle)
                && minimumZ(minimumZ, *lower) > maximumZ(maximumZ, *upper)
                && uint64_t(extreme->z) - uint64_t(upper->z) == extremeOffset
                && maximumZ(maximumZ, *lower) < std::numeric_limits<int64_t>::max() - 4
                && bar->z > maximumZ(maximumZ, *lower),
                "near-INT64_MAX z ranges recover into disjoint Window subtrees while preserving sibling order and TaskBar priority");
            auto settledZ = lower->z;
            for (int32_t i = 0; i < 5; ++i) lower->BringToFront();
            check(lower->z == settledZ && minimumZ(minimumZ, *lower) > maximumZ(maximumZ, *upper),
                "an overflow-recovered front Window remains stable when repeatedly raised");
            middle->BringToFront();
            bar->Update();
            check(minimumZ(minimumZ, *middle) > maximumZ(maximumZ, *lower)
                && minimumZ(minimumZ, *lower) > maximumZ(maximumZ, *upper)
                && uint64_t(extreme->z) - uint64_t(upper->z) == extremeOffset
                && bar->z > maximumZ(maximumZ, *middle),
                "a later raise after overflow recovery still preserves custom z offsets, stacking and task input priority");
            root->Clear();
        }

        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto bar = root->Make<xx::TaskBar>();
            bar->Init();
            auto window = root->Make<xx::Window>();
            window->Init(100, { -160, -80 }, 0, { 320, 240 }, "Sole Window at z ceiling");
            window->SetTaskBar(bar);
            auto extreme = window->MakeContent<xx::Node>();
            extreme->Init(std::numeric_limits<int64_t>::max());
            auto offset = uint64_t(extreme->z) - uint64_t(window->z);
            window->BringToFront();
            bar->Update();
            auto button = bar->FindButton(window.pointer);
            check(uint64_t(extreme->z) - uint64_t(window->z) == offset
                && maximumZ(maximumZ, *window) < std::numeric_limits<int64_t>::max() - 4
                && bar->z > maximumZ(maximumZ, *window)
                && button && button->z > bar->z,
                "a sole Window whose deep content reaches INT64_MAX shifts down intact to restore TaskBar and task input priority");
            auto settledZ = window->z;
            window->BringToFront();
            bar->Update();
            check(window->z == settledZ && uint64_t(extreme->z) - uint64_t(window->z) == offset,
                "a sole Window stays at its recovered z after a later raise and automatic update");
            root->Clear();
        }

        {
            auto previousShader = game.shader;
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto window = root->Make<xx::Window>();
            window->Init(100, { -160, -80 }, 0, { 320, 240 }, "Scissor policy");
            auto& content = window->RefContent();
            ScissorShader shader;
            xx::List<int32_t> order;
            auto makeDrawNode = [&](xx::ScrollView& view, int32_t id, int64_t z) {
                auto node = view.MakeContent<ScissorDrawNode>();
                node->order = &order;
                node->shader = &shader;
                node->id = id;
                node->Init(z, { 10, 10 }, 0, 1, { 20, 20 });
                return node;
            };
            makeDrawNode(content, 2, content.z + 2);
            auto first = makeDrawNode(content, 1, content.z + 1);
            auto draw = [&] {
                order.Clear();
                shader.ends = 0;
                game.shader = &shader;
                game.DrawNode(&content);
                return shader.ends;
            };
            auto drawsOnceInOrder = [&] { return order.len == 2 && order[0] == 1 && order[1] == 2; };
            check(content.IsScissorEnabled() && draw() == 2 && !game.shader && drawsOnceInOrder(),
                "Window content clips by default and ends batches before and after drawing its children once in z order");
            content.SetScissorEnabled(false);
            check(draw() == 0 && game.shader == &shader && drawsOnceInOrder(),
                "explicitly disabling content scissor keeps the batch open without changing draw order or duplicating children");
            check(content.children[0]->scissor.TryGetPointer() == &content
                && first->scissor.TryGetPointer() == &content
                && first->PosInScissor(center(*first))
                && !first->PosInScissor(content.worldMaxXY + xx::XY{ 1, 1 }),
                "disabling GPU scissor preserves content ownership and viewport input boundaries");
            content.SetScissorEnabled();
            check(draw() == 2 && !game.shader && drawsOnceInOrder(),
                "reenabling content scissor restores both batch boundaries");

            content.SetScissorEnabled(false);
            auto inner = content.MakeContent<xx::ScrollView>();
            inner->Init(content.z + 3, { 10, 40 }, 0, 1, { 60, 60 }, { 60, 60 });
            makeDrawNode(*inner, 3, inner->z + 1);
            check(inner->IsScissorEnabled() && draw() == 2 && !game.shader
                && order.len == 3 && order[0] == 1 && order[1] == 2 && order[2] == 3,
                "a nested ScrollView retains its own scissor inside content that skips GPU clipping");
            inner->SetScissorEnabled(false);
            check(draw() == 0 && game.shader == &shader && order.len == 3,
                "nested ScrollViews can independently keep the same batch open");
            content.SetScissorEnabled();
            check(draw() == 2 && !game.shader && !inner->IsScissorEnabled() && order.len == 3,
                "an inner opt-out preserves the outer ScrollView batch boundaries");

            content.SetScissorEnabled(false);
            window->SetDefaults(defaults.window);
            root->Resize(1.25f);
            window->RefreshLayout();
            window->Minimize();
            window->Restore();
            window->Maximize();
            window->Restore();
            check(!content.IsScissorEnabled() && !inner->IsScissorEnabled(),
                "Window defaults, resize and state changes preserve each ScrollView scissor choice");
            inner->Init(content.z + 3, { 10, 40 }, 0, 1, { 60, 60 }, { 60, 60 });
            check(!inner->IsScissorEnabled(),
                "ScrollView reinitialization preserves an explicit scissor opt-out");
            game.shader = previousShader;
            root->Clear();
        }

        {
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto window = root->Make<xx::Window>();
            window->Init(100, { -120, -60 }, 0, { 240, 1 }, "Empty window");
            auto& content = window->RefContent();
            auto startsEmpty = close(content.size.y, 32) && content.children[0]->children.Empty();
            auto taller = defaults.window;
            taller.titleHeight = 64;
            taller.contentPaddings = { 6, 6, 6, 6 };
            window->SetDefaults(taller);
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
            auto texture = xx::MakeShared<xx::GLTexture>();
            auto cfg = defaults.window;
            cfg.background = { xx::Frame(texture, 20, 40, 80, 96), 1, { 16, 52, 8, 8 }, WithAlpha(0x5078A0_rgb, 200) };
            cfg.background.borderFrame = xx::Frame(texture, 10, 30, 100, 116);
            cfg.colorplus = .75f;
            cfg.titleHeight = 52;
            cfg.titlePaddings = { 4, 6, 3, 19 };
            cfg.contentPaddings = { 7, 11, 13, 17 };
            auto window = root->Make<xx::Window>();
            window->Init(100, { -200, 100 }, { .25f, .75f }, { 360, 300 }, "Styled", cfg);
            auto& backgroundNode = window->RefBackground();
            auto& content = window->RefContent();
            int backgroundCount{};
            for (auto const& child : window->children) backgroundCount += child->IsBaseOf<xx::Scale9>();
            check(backgroundCount == 1 && backgroundNode.s9.cacheValid && backgroundNode.s9.borderCacheValid
                && same(backgroundNode.worldMinXY, window->worldMinXY)
                && same(backgroundNode.worldMaxXY, window->worldMaxXY)
                && same(content.position, { 17, 13 }) && same(content.size, { 332, 228 })
                && !content.RefBackground().s9.frame.tex
                && close(backgroundNode.s9.cachedQuads[4].colorplus, .75f)
                && backgroundNode.s9.cachedQuads[4].color == cfg.background.color
                && window->RefTitle().txt.text == U"Styled"
                && window->z < backgroundNode.z && backgroundNode.z < content.z
                && backgroundNode.z < window->RefTitle().z && backgroundNode.z < window->RefCloseButton().z,
                "one Scale9 covers the Window while independent title, buttons and padded content sit above it");

            auto titlePosition = window->RefTitle().position;
            auto closePosition = window->RefCloseButton().position;
            auto replacement = cfg;
            replacement.background.frame = xx::Frame(texture, 200, 100, 100, 120);
            replacement.background.center = { 12, 55, 20, 12 };
            replacement.background.borderFrame = xx::Frame{};
            replacement.colorplus = .5f;
            window->SetDefaults(replacement);
            check(backgroundNode.s9.frame.uvRect.data == replacement.background.frame.uvRect.data
                && backgroundNode.s9.center.data == replacement.background.center.data
                && !backgroundNode.s9.borderFrame.tex && !backgroundNode.s9.borderCacheValid
                && close(backgroundNode.s9.cachedQuads[4].colorplus, .5f)
                && backgroundNode.s9.cachedQuads[4].color == replacement.background.color
                && same(content.position, { 17, 13 }) && same(content.size, { 332, 228 })
                && same(window->RefTitle().position, titlePosition)
                && same(window->RefCloseButton().position, closePosition),
                "replacing the nine-slice artwork and cuts clears the old border without changing Window layout");

            replacement.contentPaddings = { 19, 23, 29, 31 };
            window->RefreshLayout();
            check(same(content.position, { 17, 13 }) && same(content.size, { 332, 228 }),
                "changing the original Window defaults leaves a configured instance untouched");
            window->SetDefaults(replacement);
            check(same(content.position, { 31, 29 }) && same(content.size, { 306, 200 })
                && same(window->RefTitle().position, titlePosition)
                && same(window->RefCloseButton().position, closePosition),
                "asymmetric content paddings resize the viewport independently of title and button placement");

            window->alpha = .5f;
            root->Resize({ 2, 3 });
            window->RefreshLayout();
            window->RefreshLayout();
            bool alphaStable = backgroundNode.s9.color.a == 200;
            for (auto const& quad : backgroundNode.s9.cachedQuads)
                alphaStable &= quad.color == WithAlpha(0x5078A0_rgb, 100) && close(quad.colorplus, .5f);
            check(alphaStable && same(backgroundNode.worldMinXY, window->worldMinXY)
                && same(backgroundNode.worldMaxXY, window->worldMaxXY),
                "Window background follows parent scaling and preserves tint, brightness and alpha across repeated refreshes");

            auto normalPosition = window->position;
            auto normalSize = window->size;
            auto titleTop = window->worldMaxXY.y;
            window->Minimize();
            auto fitsMinimized = same(backgroundNode.worldMinXY, window->worldMinXY)
                && same(backgroundNode.worldMaxXY, window->worldMaxXY)
                && close(window->size.y, 52) && close(window->worldMaxXY.y, titleTop) && !content.visible;
            window->Restore();
            auto restores = same(window->position, normalPosition) && same(window->size, normalSize)
                && same(backgroundNode.worldMaxXY, window->worldMaxXY) && content.visible;
            window->Maximize();
            auto fitsMaximized = same(backgroundNode.worldMinXY, game.worldMinXY)
                && same(backgroundNode.worldMaxXY, game.worldMaxXY);
            window->Restore();
            check(fitsMinimized && restores && fitsMaximized
                && same(backgroundNode.worldMinXY, window->worldMinXY)
                && same(backgroundNode.worldMaxXY, window->worldMaxXY)
                && same(window->size, normalSize),
                "the same Window background tracks minimized, maximized and restored bounds under parent scaling");
            window->chrome.titleHeight = 1;
            window->RefreshLayout();
            auto usesMinimumTitleHeight = close(content.size.y, 228);
            titleTop = window->worldMaxXY.y;
            window->Minimize();
            check(usesMinimumTitleHeight && close(window->size.y, 24)
                && close(window->worldMaxXY.y, titleTop)
                && same(backgroundNode.worldMaxXY, window->worldMaxXY),
                "an undersized titleHeight uses the same minimum for content layout and minimized title placement");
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
            check(lower->RefTitle().txt.text == U"Window A"
                && lower->RefTitle().worldMinXY.x < minButton.worldMinXY.x
                && minButton.worldMinXY.x < maxButton.worldMinXY.x
                && maxButton.worldMinXY.x < closeButton.worldMinXY.x
                && close(closeButton.worldMaxXY.x, lower->worldMaxXY.x - defaults.window.titlePaddings.right),
                "Window places its title at the left and minimize, maximize, close at the right");

            click(center(*covered));
            check(!coveredClicks, "a front Window's empty content blocks clicks on covered controls");
            click(center(*exposed));
            check(exposedClicks == 1 && minimumZ(minimumZ, *lower) > maximumZ(maximumZ, *upper),
                "clicking an exposed child raises the entire Window subtree and activates the child");

            auto beforeDrag = lower->position;
            auto titlePoint = lower->trans()({ 20, lower->size.y - defaults.window.titleHeight * 0.5f });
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
                && close(lower->size.y, defaults.window.titleHeight),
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

            auto makeDropdown = [](xx::Window& window) {
                auto list = window.MakeContent<xx::DropDownList>();
                list->InitBegin(window.RefContent().z + 2, { 40, 8 }, 0, { 160, 36 });
                list->items.Add(U"A", U"B");
                list->InitEnd();
                return list;
            };
            auto blocked = makeDropdown(*upper);
            blocked->PopList();
            check(!blocked->IsOpen(), "a background Window cannot open a dropdown over a modal");

            // Leave room below the content clip for both popup rows.
            modal->chrome.contentPaddings.bottom = game.windowSize.y * .5f;
            modal->RefreshLayout();
            auto list = makeDropdown(*modal);
            int changes{}, dismissals{};
            list->onSelectedIndexChanged = [&](int32_t) { ++changes; };
            list->onPopClosed = [&] { ++dismissals; };
            click(center(*list));
            check(list->IsOpen() && game.IsUIInputAllowed(&list->RefPopupDismissArea())
                && !modal->RefContent().PosInArea(center(*list->ItemsAt(1))),
                "a modal dropdown opens beyond the content clip within the active input scope");
            if (list->IsOpen()) click(center(*list->ItemsAt(1)));
            check(!list->IsOpen() && list->selectedIndex == 1 && changes == 1 && dismissals == 1,
                "clicking a row outside the modal content clip commits once");

            click(center(*list));
            if (list->IsOpen()) click(center(modal->RefCloseButton()));
            check(!list->IsOpen() && modal->IsModal() && changes == 1 && dismissals == 2,
                "an outside click dismisses the dropdown without activating the Window close button");
            click(center(*list));
            auto esc = root->FindTopESCHandler();
            if (list->IsOpen() && esc == &list->RefPopupDismissArea()) esc->HandleESC();
            check(!list->IsOpen() && root->FindTopESCHandler() == modal.pointer && changes == 1 && dismissals == 3,
                "Escape dismisses the dropdown and returns Escape handling to the modal Window");

            click(center(*list));
            auto nested = root->Make<xx::Window>();
            nested->Init(800, 0, 0, { 320, 240 }, "Nested modal");
            nested->Maximize();
            nested->SetModal();
            game.UpdateUILayout();
            check(!list->IsOpen() && dismissals == 4 && root->FindTopESCHandler() == nested.pointer,
                "a new modal closes the previous Window's dropdown before input dispatch");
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
            auto rightEdge = [&] { return window->worldMaxXY.x - defaults.window.titlePaddings.right; };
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
                titleLengths[visibleCount] = window->RefTitle().txt.text.size();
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
            auto replacement = defaults.window;
            replacement.buttonWidth = 52;
            window->SetDefaults(replacement);
            check(kept && visibilityKept()
                && close(minimize.worldMaxXY.x, closeButton.worldMinXY.x)
                && close(closeButton.size.x, 52),
                "Window state transitions and updated defaults preserve chrome visibility");
            root->Clear();
        }
        {
            game.uiHandler.Reset();
            game.SetUIKeyboardHandler({});
            game.uiAutoUpdates.Clear();
            auto root = xx::MakeShared<xx::Node>();
            root->InitRoot(1);
            auto window = root->Make<xx::Window>();
            auto texture = xx::MakeShared<xx::GLTexture>();
            auto cfg = defaults.window;
            cfg.background = { xx::Frame(texture, 100, 100, 80, 96), 1, { 16, 52, 8, 8 } };
            cfg.textColor = WithAlpha(0x285078_rgb, 160);
            cfg.minimizeFrame = xx::Frame(texture, 10, 20, 16, 10);
            cfg.maximizeFrame = xx::Frame(texture, 30, 20, 15, 15);
            cfg.restoreFrame = xx::Frame(texture, 50, 20, 12, 12);
            cfg.closeFrame = xx::Frame(texture, 70, 20, 72, 24);
            window->Init(100, { -300, -180 }, 0, { 360, 300 }, "Frame chrome", cfg);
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
            auto capture = [&](xx::Node& node) {
                quad.count = 0;
                quad.lastTexture = nullptr;
                node.Draw();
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
            auto backgroundSubmissions = capture(window->RefBackground());
            check(backgroundSubmissions.size() == 9
                && backgroundSubmissions[4].texRect.data == xx::UVRect{ 116, 152, 8, 8 }.data
                && capture(*window).empty() && capture(window->RefContent().RefBackground()).empty(),
                "Window submits only its single nine-slice background and leaves content and chrome drawing independent");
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

            window->chrome.restoreFrame = xx::Frame{};
            window->chrome.closeFrame = xx::Frame{};
            window->Minimize();
            minimizedIcon = capture(minimize);
            window->Restore();
            window->Maximize();
            maximizedIcon = capture(maximize);
            window->Restore();
            check(solidOnly(minimizedIcon, 2) && solidOnly(maximizedIcon, 8)
                && solidOnly(capture(closeButton), 2) && uses(capture(minimize), window->chrome.minimizeFrame),
                "missing state Frames use their original symbols independently of other configured Frames");
            window->chrome.maximizeFrame.uvRect.w = 0;
            auto zeroWidthIcon = capture(maximize);
            window->chrome.maximizeFrame.uvRect.w = 15;
            window->chrome.maximizeFrame.uvRect.h = 0;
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
            check(uses(icon, window->chrome.minimizeFrame) && same(icon[0].scale, minimize.worldScale)
                && centered(icon[0], minimize) && icon[0].color == 0xFFFFFF7F_rgba,
                "small chrome Frames remain at their natural size, center under parent scaling and preserve image colors and alpha");
            minimize.enabled = false;
            icon = capture(minimize);
            check(uses(icon, window->chrome.minimizeFrame) && icon[0].color == 0xFFFFFF26_rgba,
                "disabled chrome Frames keep the existing dimmed alpha");
            window->chrome.closeFrame = xx::Frame(texture, 70, 20, 72, 24);
            icon = capture(closeButton);
            check(uses(icon, window->chrome.closeFrame) && centered(icon[0], closeButton)
                && close(icon[0].scale.x / closeButton.worldScale.x, .5f)
                && close(icon[0].scale.y / closeButton.worldScale.y, .5f),
                "oversized chrome Frames shrink uniformly into the button's inset area");
            closeButton.hovered = true;
            icon = capture(closeButton);
            check(icon.size() == 2 && icon[0].texRect.data == game.uiTextInputRect.uvRect.data
                && icon[0].color == window->chrome.closeHoverColor && icon[1].texRect.data == window->chrome.closeFrame.uvRect.data,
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
        game.uiDefaults = std::move(previousDefaults);
        game.worldMinXY = previousMin;
        game.worldMaxXY = previousMax;
        game.windowSize = previousSize;
        game.mousePos = previousMouse;
        game.delta = previousDelta;
        game.wheelTimeouts = previousWheelTimeouts;
    }
}
