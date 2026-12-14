#pragma once

namespace dropdownlist2_smoke {

    template<typename Check>
    void Run(xx::GameBase& game, Check&& check) {
        auto previousMin = game.worldMinXY;
        auto previousMax = game.worldMaxXY;
        auto previousWindowSize = game.windowSize;
        auto previousMousePos = game.mousePos;
        auto previousDelta = game.delta;
        game.uiHandler.Reset();
        game.uiAutoUpdates.Clear();
        for (auto& state : game.mouse) state.Release();
        game.delta = 1.f / 60.f;
        auto screen = [&](xx::XY halfSize) {
            game.windowSize = halfSize * 2;
            game.worldMinXY = -halfSize;
            game.worldMaxXY = halfSize;
        };
        screen({ 400, 300 });

        xx::UIDefaults defaults;
        auto font = xx::MakeShared<xx::BMFont>();
        font->charArray.fill({});
        font->fontSize = font->lineHeight = 24;
        defaults.font = font;
        xx::Frame icon;
        icon.uvRect = { 0, 0, 8, 8 };
        xx::S9Cfg background;
        background.frame.uvRect = { 0, 0, 16, 16 };
        background.textureScale = 1;
        background.center = { 2, 2, 2, 2 };
        background.color = 0xFFFFFF_rgb;
        defaults.dropDownList.font = defaults.dropDownListItem.font = font;
        defaults.dropDownList.paddings = defaults.dropDownListItem.paddings = { 4, 6, 4, 6 };
        defaults.dropDownList.icon = defaults.dropDownListItem.icon = icon;
        defaults.dropDownList.background = defaults.dropDownList.popup = background;
        defaults.dropDownListItem.textColor = 0xFFFFFF_rgb;
        defaults.dropDownListItem.markerColor = 0xFFFFFF_rgb;
        defaults.dropDownListItem.selectedMarkerColor = 0x00FF00_rgb;
        defaults.scrollView.background = background;
        defaults.scrollView.scrollBarTrack = defaults.scrollView.scrollBarThumb = background;
        defaults.scrollView.scrollBarWidth = 8;
        defaults.scrollView.scrollBarVerticalAlpha = 1;
        defaults.dropDownList.onStateChanged2 = [](xx::DropDownList2& list, xx::UIState state) {
            list.SetPopupColor(state == xx::UIState::Highlight ? 0x0000FF_rgb : 0xFFFFFF_rgb);
            list.SetColorplus(state == xx::UIState::Highlight ? 2.f : 1.f);
        };
        defaults.dropDownListItem.onStateChanged2 = [](xx::DropDownList2Item& item, xx::UIState state) {
            item.SetColorplus(state == xx::UIState::Disabled ? .5f : state == xx::UIState::Highlight ? 3.f : 1.f);
        };

        auto root = xx::MakeShared<xx::Node>();
        root->InitRoot(1);
        auto make = [&](xx::Node& parent, xx::XY pos, xx::XY size, int32_t count = 20, int32_t selected = 0) {
            auto control = parent.Make<xx::DropDownList2>();
            control->InitBegin(50000, pos, 0, size, defaults);
            for (int32_t i = 0; i < count; ++i) control->items.Emplace(std::u32string(1, char32_t(U'A' + i)));
            control->InitEnd(selected);
            control->onSelectedIndexChanged = [](int32_t) {};
            return control;
        };
        auto closeTo = [](float a, float b) { return std::abs(a - b) < 0.001f; };
        auto insideScreen = [&](xx::Node const& node) {
            return node.worldMinXY.x >= game.worldMinXY.x - 0.001f
                && node.worldMinXY.y >= game.worldMinXY.y - 0.001f
                && node.worldMaxXY.x <= game.worldMaxXY.x + 0.001f
                && node.worldMaxXY.y <= game.worldMaxXY.y + 0.001f;
        };
        auto center = [](xx::Node const& node) { return (node.worldMinXY + node.worldMaxXY) * 0.5f; };
        auto ordered = [&](xx::DropDownList2& control) {
            for (int32_t i = 0; i < control.items.len; ++i) {
                auto row = control.ItemsAt(i);
                if (row->idx != i || row->RefText().text != control.items[i]) return false;
                if (i && row->worldMaxXY.y >= control.ItemsAt(i - 1)->worldMaxXY.y) return false;
            }
            return true;
        };

        auto usesFallbackFont = [&](auto& control) {
            auto saved = game.uiDefaults.font;
            game.uiDefaults.font = font;
            control.InitBegin(50000, { -100, 100 }, 0, { 200, 40 }, xx::UIDefaults{});
            game.uiDefaults.font = saved;
            if (control.RefSelectedText().bmf != font || control.itemDefaults.font != font) return false;
            control.items.Emplace(U"A");
            control.InitEnd();
            control.PopList();
            return control.IsOpen() && control.ItemsAt(0)->RefText().bmf == font;
        };
        {
            auto list = root->Make<xx::DropDownList>();
            check(usesFallbackFont(*list), "DropDownList captures the fallback font for its field and delayed rows");
            list->SwapRemove();
            auto list2 = root->Make<xx::DropDownList2>();
            check(usesFallbackFont(*list2), "DropDownList2 captures the fallback font for its field and delayed rows");
            list2->CloseList();
            list2->SwapRemove();
        }

        {
            // Capture the row background quad without submitting a GPU batch.
            auto previousRect = game.uiTextInputRect;
            auto& quad = game.shaderQuad;
            auto previousShader = game.shader;
            auto previousCount = quad.count;
            auto previousTexture = quad.lastTexture;
            auto texture = xx::MakeShared<xx::GLTexture>();
            game.uiTextInputRect = xx::Frame(texture, 0, 0, 1, 1);
            game.shader = &quad;
            auto checkHover = [&](auto& control) {
                auto style = defaults;
                style.dropDownList.popup.frame = xx::Frame(texture, 0, 0, 6, 6);
                style.dropDownListItem.hoverBackgroundBrightness = .4f;
                control.InitBegin(50000, { -100, 100 }, 0, { 200, 40 }, style);
                control.items.Emplace(U"A");
                control.items.Emplace(U"B");
                control.InitEnd();
                control.PopList();
                auto selected = control.ItemsAt(0);
                auto row = control.ItemsAt(1);
                auto draw = [&](auto item) {
                    quad.count = 0;
                    quad.lastTexture = nullptr;
                    item->Draw();
                    return quad.count;
                };
                game.mousePos = center(*row);
                row->OnMouseMove();
                check(draw(selected) == 0 && draw(row) == 1 && quad.data[0].color == xx::RGBA8{ 102, 102, 102, 102 }
                    && quad.data[0].pos == row->worldMinXY + xx::XY{ 2, 2 } && quad.data[0].scale == xx::XY{ 196, 38 }
                    && row->z < row->RefText().z && row->z < row->RefSelectionMarker().z
                    && selected->RefSelectionMarker().color == 0x00FF00_rgb,
                    "dropdown hover brightens only the pointed row inside the popup border, behind its text and marker");
                row->hoverBackgroundBrightness = 0;
                check(draw(row) == 0, "zero dropdown hover brightness disables the background");
                row->hoverBackgroundBrightness = -.4f;
                row->alpha = .5f;
                check(draw(row) == 1 && quad.data[0].color == xx::RGBA8{ 0, 0, 0, 51 },
                    "negative dropdown hover brightness darkens the row and respects alpha");
                row->enabled = false;
                row->FillTransRecursive();
                check(draw(row) == 0, "disabled dropdown rows suppress the hover background");
                row->enabled = true;
                row->FillTransRecursive();
                game.mousePos = center(*selected);
                row->Update();
                check(draw(row) == 0 && !row->highLight, "leaving a dropdown row clears its hover background");
            };
            auto list = root->Make<xx::DropDownList>();
            checkHover(*list);
            list->SwapRemove();
            auto list2 = root->Make<xx::DropDownList2>();
            checkHover(*list2);
            list2->CloseList();
            list2->SwapRemove();
            game.mousePos = previousMousePos;
            game.uiTextInputRect = std::move(previousRect);
            quad.count = previousCount;
            quad.lastTexture = previousTexture;
            game.shader = previousShader;
        }

        auto resizeOpenList = [&](auto& control) {
            control.InitBegin(50000, { -100, 100 }, 0, { 200, 40 }, defaults);
            control.items.Emplace(U"A");
            control.items.Emplace(U"B");
            control.InitEnd();
            control.PopList();
            control.size = { 260, 50 };
            control.FillTransRecursive();
            auto row = control.ItemsAt(0);
            return control.RefBackground().worldSize == control.size
                && control.RefArrow().position == xx::XY{ 254, 4 }
                && control.RefArrow().fixedScale == xx::XY{ 5.25f, 5.25f }
                && control.RefSelectedText().size.y == 42
                && control.RefPopupBackground().worldSize == xx::XY{ 260, 100 }
                && row->worldSize == control.size && control.ItemsAt(1)->worldMaxXY.y == row->worldMinXY.y
                && row->RefText().size.y == 42 && row->RefText().position == xx::XY{ 48, 4 }
                && row->RefSelectionMarker().size == xx::XY{ 42, 42 };
        };
        {
            auto list = root->Make<xx::DropDownList>();
            check(resizeOpenList(*list), "DropDownList resizes the field, popup and rows together");
            list->SwapRemove();
            auto list2 = root->Make<xx::DropDownList2>();
            check(resizeOpenList(*list2), "DropDownList2 resizes the field, popup and rows together");
            list2->CloseList();
            list2->SwapRemove();
        }

        {
            auto control = make(*root, { -100, 200 }, { 200, 40 });
            check(control->RefSelectedText().color.a == 255
                && control->RefSelectedText().text == control->items[0],
                "DropDownList2 renders its selected field text with an opaque label");
            auto original = defaults;
            defaults.dropDownListItem = {};
            defaults.dropDownList.popup.color = 0xFFFF00_rgb;
            defaults.scrollView.scrollBarWidth = 20;
            control->PopList();
            auto& view = control->RefPopupScrollView();
            auto first = control->ItemsAt(0);
            check(first->RefText().bmf == font && first->RefSelectionMarker().color == 0x00FF00_rgb
                && view.RefBackground().s9.color == 0xFFFFFF_rgb && view.barDefaults.scrollBarWidth == 8,
                "DropDownList2 keeps the initial row, popup and scrollbar inputs until the popup opens");
            defaults = original;
            first->SetHighLight(true);
            check(first->RefText().colorplus == 3.f && first->RefSelectionMarker().colorplus == 3.f
                && control->RefSelectedText().colorplus == 1.f && control->ItemsAt(1)->RefText().colorplus == 1.f,
                "DropDownList2 highlights only the hovered item");
            first->SetHighLight(false);
            check(!control->popupAbove && closeTo(view.worldSize.y, 300) && insideScreen(view)
                && closeTo(view.worldMaxXY.y, control->worldMinXY.y),
                "DropDownList2 chooses the larger space below and caps a long popup at half the screen");
            check(ordered(*control) && closeTo(control->ItemsAt(0)->worldMaxXY.y, view.worldMaxXY.y),
                "DropDownList2 downward popup preserves item order and starts with its first row");
            control->SetSelectedIndex(19);
            auto selected = control->ItemsAt(19);
            check(selected->worldMinXY.y >= view.worldMinXY.y - 0.001f
                && selected->worldMaxXY.y <= view.worldMaxXY.y + 0.001f
                && control->RefSelectedText().text == control->items[19]
                && selected->RefSelectionMarker().color == 0x00FF00_rgb
                && first->RefSelectionMarker().color == 0xFFFFFF_rgb && first->RefText().colorplus == 1.f,
                "DropDownList2 programmatic selection scrolls the selected row into view");
            control->selected = true;
            control->FillTransRecursive();
            check(view.selected && control->RefPopupBackground().s9.color == 0x0000FF_rgb
                && control->RefPopupBackground().s9.colorplus == 2.f && control->RefArrow().colorplus == 2.f,
                "DropDownList2 selected owner applies its highlighted popup background to the ScrollView");
            control->CloseList();
            control->PopList();
            check(control->RefPopupBackground().s9.color == 0x0000FF_rgb
                && control->RefPopupBackground().s9.colorplus == 2.f,
                "DropDownList2 keeps the field presentation when the popup reopens in the same state");
            control->selected = false;
            control->FillTransRecursive();
            check(control->RefPopupBackground().s9.color == 0xFFFFFF_rgb
                && control->RefPopupBackground().s9.colorplus == 1.f,
                "DropDownList2 restores its popup appearance when owner selection is cleared");
            control->CloseList();
            control->SetSelectedIndex(0);
            control->position.y = -260;
            control->FillTransRecursive();
            control->PopList();
            check(control->popupAbove && closeTo(control->RefPopupScrollView().worldSize.y, 300)
                && closeTo(control->RefPopupScrollView().worldMinXY.y, control->worldMaxXY.y)
                && insideScreen(control->RefPopupScrollView()) && ordered(*control),
                "DropDownList2 near the bottom opens upward without reversing its rows");
            control->maxPopupHeight = 96;
            control->Update();
            check(closeTo(control->RefPopupScrollView().size.y, 96),
                "DropDownList2 applies a changed local popup height limit while open");
            control->CloseList();
            control->maxPopupHeight = 0;
            for (float x : { 350.f, -450.f }) {
                control->position = { x, 100 };
                control->FillTransRecursive();
                control->PopList();
                check(insideScreen(control->RefPopupScrollView()) && closeTo(control->RefPopupScrollView().worldSize.x, 200),
                    x > 0 ? "DropDownList2 shifts a right-edge popup into the screen"
                        : "DropDownList2 shifts a left-edge popup into the screen");
                control->CloseList();
            }
            screen({ 60, 100 });
            control->position = { -100, 20 };
            control->FillTransRecursive();
            control->PopList();
            check(insideScreen(control->RefPopupScrollView()) && closeTo(control->RefPopupScrollView().worldSize.x, 120)
                && closeTo(control->ItemsAt(0)->size.x, 120) && ordered(*control),
                "DropDownList2 narrows both viewport and rows when the screen is narrower than the field");
            screen({ 80, 60 });
            control->Update();
            check(control->IsOpen() && insideScreen(control->RefPopupScrollView())
                && closeTo(control->RefPopupScrollView().worldSize.y, 60)
                && closeTo(control->RefPopupDismissArea().worldSize.x, 160),
                "DropDownList2 recomputes popup bounds and outside dismissal area after a window resize");
            control->CloseList();
            control->SwapRemove();
            screen({ 400, 300 });
        }

        {
            root->position = { 30, -20 };
            root->Resize({ 2, 1.5f });
            auto host = root->Make<xx::ScrollView>();
            host->Init(49000, { -150, 30 }, 0, 1, { 280, 100 }, { 280, 200 }, defaults.scrollView);
            auto control = make(*host->children[0], { 20, 140 }, { 180, 32 });
            control->PopList();
            auto& view = control->RefPopupScrollView();
            auto outsideHostRow = control->ItemsAt(2);
            check(closeTo(view.worldSize.y, 300) && closeTo(view.size.y, 200) && view.worldScale == control->worldScale
                && closeTo(view.worldMaxXY.y, control->worldMinXY.y) && insideScreen(view),
                "DropDownList2 measures half-screen limits in world coordinates under nonuniform root scaling");
            check(control->scissor.TryGetPointer() == host.pointer && !view.scissor
                && view.parent->parent.TryGetPointer() == root.pointer
                && outsideHostRow->scissor.TryGetPointer() == &view
                && !host->PosInArea(center(*outsideHostRow)) && outsideHostRow->PosInArea(center(*outsideHostRow))
                && !control->RefPopupDismissArea().scissor,
                "DropDownList2 popup escapes an ancestor ScrollView clip while its rows retain the popup clip");
            control->maxPopupHeight = 64;
            control->Update();
            check(closeTo(view.size.y, 64) && closeTo(view.worldSize.y, 96),
                "DropDownList2 custom height uses the control's local units under root scaling");
            control->CloseList();

            host->SetInertiaEnabled(false);
            auto fieldPoint = center(*control);
            auto beforeFieldClick = host->children[0]->position;
            game.HandleMouseMove(fieldPoint);
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseMove(fieldPoint + xx::XY{ 2, 0 });
            control->Update();
            check(!control->IsOpen() && control->pressedInScissor
                && game.uiHandler.TryGetPointer() == control.pointer,
                "DropDownList2 field in a scaled ScrollView waits through sub-threshold mouse movement");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            check(control->IsOpen() && host->children[0]->position == beforeFieldClick,
                "DropDownList2 field in a scaled ScrollView opens on release without dragging its host");
            control->CloseList();
            fieldPoint = center(*control);
            game.HandleMouseMove(fieldPoint);
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseMove(fieldPoint + xx::XY{ 0, 20 });
            control->Update();
            auto beforeFieldDrag = host->children[0]->position;
            host->Update();
            check(!control->IsOpen() && !control->pressedInScissor
                && game.uiHandler.TryGetPointer() == host.pointer
                && host->children[0]->position.y > beforeFieldDrag.y,
                "DropDownList2 field dragging in a scaled ScrollView transfers capture and moves the host");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            host->Update();
            check(!control->IsOpen(), "DropDownList2 releasing a dragged field does not open a popup");

            control->PopList();
            auto& wheelView = control->RefPopupScrollView();
            host->SetMouseWheelSpeed(120);
            wheelView.SetMouseWheelSpeed(120);
            auto overlapPoint = xx::XY{ center(wheelView).x,
                std::min(wheelView.worldMaxXY.y, host->worldMaxXY.y) - 6 };
            game.HandleMouseMove(overlapPoint);
            auto beforeHostWheel = host->children[0]->position;
            auto beforePopupWheel = wheelView.children[0]->position;
            game.HandleMouseWheel(0, -1);
            wheelView.Update();
            host->Update();
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Release();
            check(host->PosInArea(overlapPoint) && wheelView.PosInArea(overlapPoint)
                && host->children[0]->position == beforeHostWheel
                && wheelView.children[0]->position.y > beforePopupWheel.y,
                "DropDownList2 overlapping popup scrolls while its dismiss layer blocks the host wheel polling");
            control->CloseList();
            game.HandleMouseMove(overlapPoint);
            game.HandleMouseWheel(0, -1);
            host->Update();
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Release();
            check(host->children[0]->position.y > beforeHostWheel.y,
                "DropDownList2 closing its popup restores wheel scrolling to the underlying host");
            control->SwapRemove();
            host->SwapRemove();
            root->position = {};
            root->Resize(1);
        }

        {
            auto control = make(*root, { -100, 160 }, { 200, 40 });
            int changes{}, closes{};
            control->onSelectedIndexChanged = [&](int32_t) { ++changes; };
            control->onPopClosed = [&] { ++closes; };
            control->PopList();
            auto& view = control->RefPopupScrollView();
            game.HandleMouseMove(center(view));
            auto beforeWheel = view.children[0]->position;
            view.SetMouseWheelSpeed(120);
            game.HandleMouseWheel(0, -1);
            view.Update();
            game.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN].Release();
            check(view.children[0]->position.y > beforeWheel.y && control->IsOpen()
                && control->selectedIndex == 0 && changes == 0,
                "DropDownList2 wheel scrolling moves content without committing a selection");
            view.UpdateContentPosition({ 0, view.basePos.y + view.dragLimit.y });
            auto row = control->ItemsAt(1);
            auto pressPoint = center(*row);
            game.HandleMouseMove(pressPoint);
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            check(row->pressed && control->IsOpen() && control->selectedIndex == 0 && changes == 0,
                "DropDownList2 row press captures input without selecting immediately");
            game.HandleMouseMove(pressPoint + xx::XY{ 0, 24 });
            row->Update();
            auto beforeDrag = view.children[0]->position;
            view.Update();
            check(game.uiHandler.TryGetPointer() == &view && !row->pressed
                && view.children[0]->position.y > beforeDrag.y,
                "DropDownList2 row drag transfers capture and the threshold displacement to ScrollView");
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            view.Update();
            check(control->IsOpen() && control->selectedIndex == 0 && changes == 0 && closes == 0,
                "DropDownList2 releasing a content drag keeps the popup open without selecting a row");
            view.SetInertiaEnabled(false);
            view.UpdateContentPosition({ 0, view.basePos.y + view.dragLimit.y });
            game.HandleMouseMove(center(*control->ItemsAt(2)));
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            check(!control->IsOpen() && control->selectedIndex == 2 && changes == 1 && closes == 1
                && control->RefSelectedText().text == control->items[2] && !game.uiHandler,
                "DropDownList2 release on a clicked row commits once updates its label and removes capture");
            control->PopList();
            game.HandleMouseMove({ 390, -290 });
            game.HandleMouseButtonPressed(GLFW_MOUSE_BUTTON_LEFT);
            game.HandleMouseButtonReleased(GLFW_MOUSE_BUTTON_LEFT);
            check(!control->IsOpen() && closes == 2 && changes == 1,
                "DropDownList2 outside mouse dispatch dismisses the popup without changing its selection");
            control->PopList();
            auto esc = root->FindTopESCHandler();
            check(esc == &control->RefPopupDismissArea(), "DropDownList2 exposes its popup as the top Escape handler");
            if (esc) esc->HandleESC();
            check(!control->IsOpen() && closes == 3 && changes == 1 && !root->FindTopESCHandler(),
                "DropDownList2 Escape removes the popup and its Escape handler exactly once");
            control->CloseList();
            check(closes == 3, "DropDownList2 repeated CloseList calls are harmless");
            control->SwapRemove();
        }

        {
            auto control = make(*root, { -100, 100 }, { 200, 40 });
            int closes{};
            control->onPopClosed = [&] {
                ++closes;
                control->CloseList();
                if (closes == 1) control->PopList();
            };
            control->PopList();
            auto oldDismiss = xx::WeakFromThis(&control->RefPopupDismissArea()).Lock();
            control->CloseList();
            check(control->IsOpen() && closes == 1 && root->children.len == 2,
                "DropDownList2 close callbacks may close again and reopen without leaving an old popup");
            oldDismiss->RequestDismiss();
            check(control->IsOpen() && closes == 1, "DropDownList2 ignores dismissal from the previous popup");
            oldDismiss.Reset();
            control->onPopClosed = {};
            control->CloseList();
            control->onAfterPop = [&] { control->CloseList(); };
            control->PopList();
            check(!control->IsOpen() && root->children.len == 1,
                "DropDownList2 onAfterPop may immediately close the newly opened popup");
            control->onAfterPop = {};
            control->PopList();
            auto popup = xx::WeakFromThis(&control->RefPopupScrollView());
            auto dismiss = xx::WeakFromThis(&control->RefPopupDismissArea());
            auto owner = xx::WeakFromThis(control.pointer);
            control->ItemsAt(0)->SetToUIHandler(true);
            control->SwapRemove();
            control.Reset();
            game.ExecuteDelayUpdates();
            check(!owner && !popup && !dismiss && !game.uiHandler && root->children.Empty()
                && !root->FindTopESCHandler(),
                "DropDownList2 destruction removes its detached popup registered rows capture and Escape handler");

            auto destroyOnClose = make(*root, { -100, 100 }, { 200, 40 });
            auto weak = xx::WeakFromThis(destroyOnClose.pointer);
            destroyOnClose->onPopClosed = [&] { destroyOnClose->SwapRemove(); destroyOnClose.Reset(); };
            destroyOnClose->PopList();
            destroyOnClose->CloseList();
            check(!weak && root->children.Empty(),
                "DropDownList2 remains safe when a close callback destroys its owner");

            auto destroyOnUpdate = make(*root, { -100, 100 }, { 200, 40 });
            auto weakUpdated = xx::WeakFromThis(destroyOnUpdate.pointer);
            destroyOnUpdate->onPopClosed = [&] { destroyOnUpdate->SwapRemove(); destroyOnUpdate.Reset(); };
            destroyOnUpdate->PopList();
            destroyOnUpdate->enabled = false;
            destroyOnUpdate->Update();
            check(!weakUpdated && root->children.Empty(),
                "DropDownList2 automatic disabled-state closure safely allows its callback to destroy the owner");

            auto zeroSize = make(*root, { -100, 100 }, { 200, 40 });
            zeroSize->PopList();
            zeroSize->size = {};
            zeroSize->FillTransRecursive();
            zeroSize->Update();
            check(!zeroSize->IsOpen() && !root->FindTopESCHandler(),
                "DropDownList2 changing an open field to zero size closes its invalid popup on update");
            zeroSize->SwapRemove();

            auto onlyRootOwned = make(*root, { -100, 100 }, { 200, 40 });
            auto rawOwner = onlyRootOwned.pointer;
            auto weakRootOwned = xx::WeakFromThis(rawOwner);
            rawOwner->PopList();
            auto weakRootPopup = xx::WeakFromThis(&rawOwner->RefPopupScrollView());
            rawOwner->ItemsAt(0)->SetToUIHandler(true);
            onlyRootOwned.Reset();
            rawOwner->SwapRemove();
            check(!weakRootOwned && !weakRootPopup && !game.uiHandler && !root->FindTopESCHandler(),
                "DropDownList2 root-only owner removal immediately releases popup children capture and Escape input");
            game.ExecuteDelayUpdates();
            check(root->children.Empty(),
                "DropDownList2 root-only owner removal defers sibling layer removal until root mutation is finished");

            auto branch = root->Make<xx::Node>();
            branch->Init();
            auto field = make(*branch, { -100, 100 }, { 200, 40 }, 2);
            field->PopList();
            auto culledPopup = xx::WeakFromThis(&field->RefPopupScrollView());
            branch->culled = true;
            game.UpdateUILayout();
            field->PopList();
            check(!field->IsOpen() && !culledPopup && !root->FindTopESCHandler(),
                "culling the field closes its root popup before input and prevents reopening");
            branch->SwapRemove();
            auto empty = make(*root, { -100, 100 }, { 200, 40 }, 0);
            empty->PopList();
            empty->SetSelectedIndex(0);
            check(empty->selectedIndex == -1 && empty->RefSelectedText().text.empty() && !empty->IsOpen(),
                "DropDownList2 empty items keep an empty selection and never open a popup");
            empty->SwapRemove();
            auto shortList = make(*root, { -100, 100 }, { 200, 40 }, 2);
            shortList->PopList();
            check(closeTo(shortList->RefPopupScrollView().size.y, 80)
                && !shortList->RefPopupScrollView().scrollBars[1]->visible,
                "DropDownList2 short popup fits its rows and hides the unnecessary scrollbar");
            shortList->SetEnabledRecursive(false);
            shortList->Update();
            shortList->PopList();
            check(!shortList->IsOpen(), "DropDownList2 disabling an open control closes its popup and prevents reopening");
            shortList->SwapRemove();
        }

        root->Clear();
        root.Reset();
        game.uiHandler.Reset();
        game.uiAutoUpdates.Clear();
        for (auto& state : game.mouse) state.Release();
        game.worldMinXY = previousMin;
        game.worldMaxXY = previousMax;
        game.windowSize = previousWindowSize;
        game.mousePos = previousMousePos;
        game.delta = previousDelta;
    }
}
