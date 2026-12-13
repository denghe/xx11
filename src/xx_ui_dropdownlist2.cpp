#include "xx_ui_dropdownlist2.h"
#include "xx_gamebase.h"

namespace xx {

	DropDownList2& DropDownList2::InitBegin(int64_t z_, XY position_, XY anchor_, XY fixedSize_) {
		RemovePopup();
		SetToUIHandler(false);
		children.Clear();
		focused = pressedInScissor = false;
		InitDerived<DropDownList2>(z_, position_, anchor_, scale, fixedSize_);
		return *this;
	}

	void DropDownList2::InitEnd(int32_t selectedIndex_) {
		assert(children.Empty());
		Make<Label>();
		RefSelectedText().color = RGBA8_White;
		Make<Image>();
		Make<Scale9>();
		FillTransRecursive();
		SetSelectedIndex(selectedIndex_);
		onClicked = [w = WeakFromThis(this)] { if (w) w->PopList(); };
	}

	void DropDownList2::SetSelectedIndex(int32_t selectedIndex_) {
		if (!items.Empty() && (selectedIndex_ < 0 || selectedIndex_ >= items.len)) return;
		selectedIndex = items.Empty() ? -1 : selectedIndex_;
		if (selectedIndex < 0) RefSelectedText().Clear();
		else RefSelectedText().SetText(items[selectedIndex]);
		if (IsOpen()) {
			for (auto& item : RefPopupScrollView().children[0]->children) item->FillTransRecursive();
			EnsureSelectedVisible();
		}
	}

	ScrollView& DropDownList2::RefPopupScrollView() const {
		assert(popupLayer);
		return popupLayer->At<ScrollView>(0);
	}

	Background& DropDownList2::RefPopupDismissArea() const {
		assert(popupLayer);
		return popupLayer->At<Background>(1);
	}

	DropDownList2Item* DropDownList2::ItemsAt(int32_t idx_) const {
		auto& rows = RefPopupScrollView().children[0]->children;
		assert(idx_ >= 0 && idx_ < rows.len);
		return static_cast<DropDownList2Item*>(rows[idx_].pointer);
	}

	bool DropDownList2::UpdatePopupLayout() {
		if (!popupLayer) return false;
		auto& g = *GameBase::instance;
		auto screenSize = g.worldMaxXY - g.worldMinXY;
		if (worldScale.x <= 0 || worldScale.y <= 0 || size.x <= 0 || size.y <= 0
			|| screenSize.x <= 0 || screenSize.y <= 0) return false;
		auto below = std::clamp(worldMinXY.y - g.worldMinXY.y, 0.f, screenSize.y);
		auto above = std::clamp(g.worldMaxXY.y - worldMaxXY.y, 0.f, screenSize.y);
		popupAbove = above > below;
		totalSize = { size.x, size.y * items.len };
		auto height = std::min({ totalSize.y * worldScale.y, screenSize.y * 0.5f, popupAbove ? above : below });
		if (maxPopupHeight > 0) height = std::min(height, maxPopupHeight * worldScale.y);
		auto width = std::min(worldSize.x, screenSize.x);
		if (height <= 0 || width <= 0) return false;
		auto left = std::clamp(worldMinXY.x, g.worldMinXY.x, g.worldMaxXY.x - width);
		auto bottom = popupAbove ? std::clamp(worldMaxXY.y, g.worldMinXY.y, g.worldMaxXY.y)
			: std::clamp(worldMinXY.y, g.worldMinXY.y, g.worldMaxXY.y) - height;

		auto layer = popupLayer.Lock();
		auto root = layer->parent.TryGetPointer();
		if (!root || root->worldScale.x <= 0 || root->worldScale.y <= 0) return false;
		// The layer's origin is the world origin; its units follow the control's scale.
		layer->position = root->ToLocalPos({});
		layer->scale = worldScale / root->worldScale;
		layer->FillTrans();
		auto& view = RefPopupScrollView();
		auto topOffset = view.children[0]->position.y - view.basePos.y - view.dragLimit.y;
		view.position = XY{ left, bottom } / worldScale;
		view.size = XY{ width, height } / worldScale;
		totalSize.x = view.size.x;
		view.children[0]->size = totalSize;
		view.CalcDragLimit(totalSize);

		// Reuse dropdown popup backgrounds and ScrollView scrollbar styling.
		auto popupSkin = MakeShared<Skin>(*skin);
		auto apply = [](auto& viewCfg, auto const& dropdownCfg) {
			viewCfg.background = dropdownCfg.popup;
			viewCfg.backgroundPaddings = {};
			viewCfg.colorplus = dropdownCfg.colorplus;
		};
		apply(popupSkin->scrollView.normal, skin->dropDownList.normal);
		apply(popupSkin->scrollView.highlight, skin->dropDownList.highlight);
		apply(popupSkin->scrollView.dark, skin->dropDownList.dark);
		view.SetSkin(std::move(popupSkin));
		view.selected = selected;
		view.focused = focused;
		view.alpha = alpha;
		for (auto& row : view.children[0]->children) {
			auto item = static_cast<DropDownList2Item*>(row.pointer);
			item->SetSkin(skin);
			item->size = { totalSize.x, size.y };
			item->position = { 0, totalSize.y - size.y * item->idx };
			item->SetAlphaRecursive(alpha);
		}
		view.UpdateContentPosition({ 0, view.basePos.y + view.dragLimit.y + topOffset });
		view.FillTransRecursive();
		auto& dismiss = RefPopupDismissArea();
		dismiss.position = (g.worldMinXY + g.worldMaxXY) * 0.5f / worldScale;
		dismiss.size = screenSize / worldScale;
		dismiss.FillTrans();
		lastScreenMin = g.worldMinXY;
		lastScreenMax = g.worldMaxXY;
		lastMaxPopupHeight = maxPopupHeight;
		return true;
	}

	void DropDownList2::PopList() {
		if (IsOpen() || items.Empty() || children.len < 3) return;
		Node* root = this;
		for (Node* node = this; node; node = node->parent.TryGetPointer()) {
			if (!node->enabled || !node->IsShown()) return;
			root = node;
		}
		if (worldScale.x <= 0 || worldScale.y <= 0 || size.x <= 0 || size.y <= 0) return;
		auto keepAlive = WeakFromThis(this).Lock();
		LostFocus();
		auto popupZ = z;
		auto findMaxZ = [&](auto&& self, Node* node) -> void {
			popupZ = std::max(popupZ, node->z);
			for (auto& child : node->children) self(self, child.pointer);
		};
		findMaxZ(findMaxZ, root);
		popupZ = std::min(popupZ, std::numeric_limits<int64_t>::max() - 4);
		// This layer lives outside its owner's subtree, so it must follow
		// culling explicitly, even before the next automatic input update.
		struct PopupLayer : Node {
			Weak<DropDownList2> owner;
			void UpdateLayout() override {
				if (auto control = owner.Lock(); control && control->popupLayer.TryGetPointer() == this
					&& control->IsCulledInTree()) control->CloseList();
			}
		};
		auto layer = root->Make<PopupLayer>();
		layer->owner = WeakFromThis(this);
		layer->TryRegisterLayoutUpdate();
		layer->scissor.Reset();
		layer->inParentArea = false;
		layer->Init();
		popupLayer = layer;
		auto view = layer->Make<ScrollView>();
		view->Init(popupZ + 2, {}, {}, 1, size, { size.x, size.y * items.len });
		view->SetMouseWheelSpeed(5.f);
		auto dismiss = layer->Make<Background>();
		dismiss->Init(popupZ + 1, view);
		dismiss->onOutsideClicked = [w = WeakFromThis(this)] { if (w) w->CloseList(); };
		for (int32_t i = 0; i < items.len; ++i) {
			auto item = view->MakeContent<DropDownList2Item>();
			item->SetSkin(skin);
			item->Init(popupZ + 3, WeakFromThis(this), i);
		}
		view->SetVerticalScrollBarEnabled();
		if (!UpdatePopupLayout()) {
			RemovePopup();
			return;
		}
		EnsureSelectedVisible();
		popupLayoutValid = true;
		TryRegisterAutoUpdate();
		if (onAfterPop) { auto callback = onAfterPop; callback(); }
	}

	void DropDownList2::EnsureSelectedVisible() {
		if (!IsOpen() || selectedIndex < 0) return;
		auto& view = RefPopupScrollView();
		auto pos = view.children[0]->position;
		auto rowTop = totalSize.y - size.y * selectedIndex;
		auto rowBottom = rowTop - size.y;
		if (pos.y + rowTop > view.size.y) pos.y = view.size.y - rowTop;
		else if (pos.y + rowBottom < 0) pos.y = -rowBottom;
		view.UpdateContentPosition(pos);
	}

	void DropDownList2::RemovePopup(bool deferRemoval) {
		auto layer = popupLayer.Lock();
		popupLayer.Reset();
		if (!layer) return;
		auto release = [&](auto&& self, Node* node) -> void {
			node->SetToUIHandler(false);
			node->visible = node->enabled = node->escHandler = false;
			for (auto& child : node->children) self(self, child.pointer);
		};
		release(release, layer.pointer);
		if (!layer->parent) return;
		if (deferRemoval) {
			// The owner may be inside a sibling's SwapRemoveAt destructor. Mutating
			// the root's children here would reenter that unfinished removal.
			layer->children.Clear();
			GameBase::instance->delayUpdates.Emplace([w = WeakFromThis(layer.pointer)] {
				if (auto node = w.Lock(); node && node->parent) node->SwapRemove();
			});
		}
		else layer->SwapRemove();
	}

	void DropDownList2::CloseList() {
		if (!IsOpen()) return;
		auto keepAlive = WeakFromThis(this).Lock();
		RemovePopup();
		if (onPopClosed) { auto callback = onPopClosed; callback(); }
	}

	void DropDownList2::ItemCommit(int32_t idx_) {
		if (!IsOpen() || !enabled || idx_ < 0 || idx_ >= items.len) return;
		auto keepAlive = WeakFromThis(this).Lock();
		auto changed = selectedIndex != idx_;
		SetSelectedIndex(idx_);
		RemovePopup();
		// Finish all internal work before callbacks, which may reopen or destroy the control.
		auto closed = onPopClosed;
		auto changedCallback = onSelectedIndexChanged;
		if (closed) closed();
		if (changed && changedCallback) changedCallback(idx_);
	}

	void DropDownList2::TransUpdate() {
		Button::TransUpdate();
		if (IsOpen()) popupLayoutValid = UpdatePopupLayout();
	}

	int32_t DropDownList2::OnMouseDown(int32_t btnId_) {
		if (!scissor) return Button::OnMouseDown(btnId_);
		if (!enabled || !visible) return 0;
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT) return 1;
		mouseDownPos = GameBase::instance->mousePos;
		pressedInScissor = true;
		if (!focused) SetFocus();
		SetToUIHandler(true);
		TryRegisterAutoUpdate();
		return 1;
	}

	int32_t DropDownList2::OnMouseMove() {
		if (!scissor) return Button::OnMouseMove();
		if (!enabled || !visible) return 0;
		auto& g = *GameBase::instance;
		auto handler = g.uiHandler.TryGetPointer();
		if (handler == this && pressedInScissor && g.mouse[GLFW_MOUSE_BUTTON_LEFT]
			&& (g.mousePos - mouseDownPos).Mag2() > 3.f * 3.f) {
			pressedInScissor = false;
			LostFocus();
			if (scissor->IsBaseOf<ScrollView>()) {
				auto view = static_cast<ScrollView*>(scissor.GetPointer());
				view->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
				view->mouseLastPos = view->mouseDownPos = mouseDownPos;
			}
			return 1;
		}
		if (handler && handler != this) return handler == scissor.TryGetPointer();
		if (!focused) {
			SetFocus();
			TryRegisterAutoUpdate();
		}
		return 1;
	}

	int32_t DropDownList2::OnMouseUp(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT || !pressedInScissor) return 0;
		auto keepAlive = WeakFromThis(this).Lock();
		pressedInScissor = false;
		auto clicked = enabled && visible && MousePosInArea()
			&& (GameBase::instance->mousePos - mouseDownPos).Mag2() <= 3.f * 3.f;
		LostFocus();
		if (clicked) { auto callback = onClicked; if (callback) callback(); }
		return 1;
	}

	int32_t DropDownList2::Update() {
		auto keepAlive = WeakFromThis(this).Lock();
		if (IsOpen()) {
			Node* root = this;
			bool active = true;
			for (Node* node = this; node; node = node->parent.TryGetPointer()) {
				active &= node->enabled && node->IsShown();
				root = node;
			}
			if (!active || !popupLayoutValid || root != popupLayer->parent.TryGetPointer()) CloseList();
			else {
				auto& g = *GameBase::instance;
				if ((lastScreenMin != g.worldMinXY || lastScreenMax != g.worldMaxXY
					|| lastMaxPopupHeight != maxPopupHeight) && !UpdatePopupLayout()) CloseList();
			}
		}
		int32_t result = 1;
		if (scissor) {
			auto& g = *GameBase::instance;
			if (pressedInScissor) {
				if (g.mouse[GLFW_MOUSE_BUTTON_LEFT]) OnMouseMove();
				else OnMouseUp(GLFW_MOUSE_BUTTON_LEFT);
			}
			if (focused && (!enabled || !visible || !MousePosInArea() || g.uiHandler.TryGetPointer() != this)) LostFocus();
			if (focused || pressedInScissor) result = 0;
		}
		else if (focused) result = Button::Update();
		return IsOpen() ? 0 : result;
	}

	DropDownList2::~DropDownList2() { RemovePopup(true); }

	void DropDownList2Item::Init(int64_t z_, Weak<DropDownList2> owner_, int32_t idx_) {
		owner = std::move(owner_);
		idx = idx_;
		InitDerived<DropDownList2Item>(z_, {}, { 0, 1 }, 1, owner->size);
		Make<Image>();
		Make<Label>();
		FillTransRecursive();
		RefText().SetText(owner->items[idx]);
	}

	void DropDownList2Item::SetHighLight(bool enable) {
		if (highLight == enable) return;
		highLight = enable;
		FillTransRecursive();
		if (enable) TryRegisterAutoUpdate();
	}

	int32_t DropDownList2Item::OnMouseDown(int32_t btnId_) {
		if (!enabled || !visible || !owner || !owner->enabled) return 0;
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT) return 1;
		pressed = true;
		mouseDownPos = GameBase::instance->mousePos;
		SetToUIHandler(true);
		SetHighLight(true);
		TryRegisterAutoUpdate();
		return 1;
	}

	int32_t DropDownList2Item::OnMouseMove() {
		if (!enabled || !visible || !owner || !owner->enabled) return 0;
		auto& g = *GameBase::instance;
		if (pressed && g.uiHandler.TryGetPointer() == this && g.mouse[GLFW_MOUSE_BUTTON_LEFT]
			&& (g.mousePos - mouseDownPos).Mag2() > 3.f * 3.f) {
			pressed = false;
			SetToUIHandler(false);
			SetHighLight(false);
			auto& view = owner->RefPopupScrollView();
			view.OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
			// Include the displacement that crossed the drag threshold.
			view.mouseLastPos = view.mouseDownPos = mouseDownPos;
			return 1;
		}
		if (g.uiHandler && g.uiHandler.TryGetPointer() != this) return 1;
		SetHighLight(true);
		return 1;
	}

	int32_t DropDownList2Item::OnMouseUp(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT || !pressed) return 0;
		pressed = false;
		SetToUIHandler(false);
		auto control = owner.Lock();
		if (enabled && visible && control && control->enabled && MousePosInArea()
			&& (GameBase::instance->mousePos - mouseDownPos).Mag2() <= 3.f * 3.f) control->ItemCommit(idx);
		return 1;
	}

	int32_t DropDownList2Item::Update() {
		auto& g = *GameBase::instance;
		if (pressed && g.uiHandler.TryGetPointer() == this) {
			if (!g.mouse[GLFW_MOUSE_BUTTON_LEFT]) return OnMouseUp(GLFW_MOUSE_BUTTON_LEFT);
			OnMouseMove();
		}
		else pressed = false;
		if (!enabled || !visible || !owner || !owner->enabled || !MousePosInArea()
			|| (g.uiHandler && g.uiHandler.TryGetPointer() != this)) {
			SetHighLight(false);
			return pressed ? 0 : 1;
		}
		return 0;
	}
}
