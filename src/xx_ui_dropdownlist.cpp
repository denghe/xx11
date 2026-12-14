#pragma once
#include "xx_ui_dropdownlist.h"
#include "xx_gamebase.h"

namespace xx {

	void DropDownList::SetAppearance(DropDownListDefaults const& cfg) {
		popupDefaults.background = cfg.popup;
		popupDefaults.colorplus = cfg.colorplus;
		RefBackground().size = size;
		auto h = size.y - cfg.paddings.TopBottom();
		auto& text = RefSelectedText();
		text.position = cfg.paddings.LeftBottom();
		if (cfg.font) text.txt.bmf = cfg.font;
		text.txt.fontSize = h;
		text.txt.color = cfg.textColor;
		text.txt.colorplus = cfg.colorplus;
		if (!text.txt.text.empty()) text.RebuildGlyphs();

		auto& arrow = RefArrow();
		arrow.position = { size.x - cfg.paddings.right, cfg.paddings.bottom };
		arrow.size = h;
		arrow.SetFrame(cfg.icon);
		arrow.color = RGBA8_White;
		arrow.colorplus = cfg.colorplus;

		RefBackground().Set(cfg.background, cfg.colorplus);
		if (IsOpen()) RefPopupBackground().Set(cfg.popup, cfg.colorplus);
	}

	void DropDownList::SetPopupColor(RGBA8 color) {
		popupDefaults.background.color = color;
		if (IsOpen()) RefPopupBackground().s9.color = color;
	}

	void DropDownList::SetColorplus(float v) {
		RefSelectedText().txt.colorplus = RefArrow().colorplus = RefBackground().s9.colorplus = v;
		popupDefaults.colorplus = v;
		if (IsOpen()) RefPopupBackground().s9.colorplus = v;
	}

	DropDownList& DropDownList::SetDefaults(UIDefaults const& defaults) {
		lastState = UIState::Unknown;
		onStateChanged = defaults.dropDownList.onStateChanged;
		// The field styles the popup background. Only the scrollbars have independent states.
		static_cast<ScrollBarDefaults&>(popupDefaults) = defaults.scrollView;
		auto const& fallback = defaults.font ? defaults.font : GameBase::instance->uiDefaults.font;
		if (!defaults.dropDownList.font) RefSelectedText().txt.bmf = fallback;
		SetAppearance(defaults.dropDownList);
		itemDefaults = defaults.dropDownListItem;
		if (!itemDefaults.font) itemDefaults.font = fallback;
		if (IsOpen()) {
			for (int32_t i = 0; i < items.len; ++i) ItemsAt(i)->SetDefaults(itemDefaults);
			RefPopupScrollView().SetDefaults(popupDefaults);
		}
		return *this;
	}

	// Preserve the active state's insets without retaining another copy of its defaults.
	static void ResizeDropDownParts(Label& text, Image& icon, float dy) {
		icon.size += dy;
		icon.RebuildScale();
		text.txt.fontSize += dy;
		text.RebuildGlyphs();
	}

	void DropDownList::ApplyLayout() {
		if (children.len < 3) return;
		auto& bg = RefBackground();
		if (bg.size != size) {
			auto delta = size - bg.size;
			bg.size = size;
			RefArrow().position.x += delta.x;
			if (delta.y) ResizeDropDownParts(RefSelectedText(), RefArrow(), delta.y);
		}
		ApplyUIState(*this, lastState, GetState());
	}

	DropDownList& DropDownList::InitBegin(int64_t z_, XY position_, XY anchor_, XY fixedSize_,
		UIDefaults const& defaults) {
		RemovePopup();
		SetToUIHandler(false);
		children.Clear();
		focused = pressedInScissor = false;
		InitDerived<DropDownList>(z_, position_, anchor_, scale, fixedSize_);
		auto& label = *Make<Label>();
		label.z = z + 1;
		label.anchor = 0;
		auto& arrow = *Make<Image>();
		arrow.z = z + 2;
		arrow.anchor = { 1, 0 };
		auto& bg = *Make<Scale9>();
		bg.z = z;
		bg.anchor = 0;
		return SetDefaults(defaults);
	}

	void DropDownList::InitEnd(int32_t selectedIndex_) {
		SetSelectedIndex(selectedIndex_);
		FillTransRecursive();
		onClicked = [w = WeakFromThis(this)] { if (w) w->PopList(); };
	}

	void DropDownList::SetSelectedIndex(int32_t selectedIndex_) {
		if (!items.Empty() && (selectedIndex_ < 0 || selectedIndex_ >= items.len)) return;
		auto previous = selectedIndex;
		selectedIndex = items.Empty() ? -1 : selectedIndex_;
		if (selectedIndex < 0) RefSelectedText().Clear();
		else RefSelectedText().SetText(items[selectedIndex]);
		if (IsOpen()) {
			if (previous != selectedIndex) {
				if (previous >= 0) ItemsAt(previous)->FillTransRecursive();
				if (selectedIndex >= 0) ItemsAt(selectedIndex)->FillTransRecursive();
			}
			EnsureSelectedVisible();
		}
	}

	ScrollView& DropDownList::RefPopupScrollView() const {
		assert(popupLayer);
		return popupLayer->At<ScrollView>(0);
	}

	Background& DropDownList::RefPopupDismissArea() const {
		assert(popupLayer);
		return popupLayer->At<Background>(1);
	}

	DropDownListItem* DropDownList::ItemsAt(int32_t idx_) const {
		auto& rows = RefPopupScrollView().children[0]->children;
		assert(idx_ >= 0 && idx_ < rows.len);
		return static_cast<DropDownListItem*>(rows[idx_].pointer);
	}

	bool DropDownList::UpdatePopupLayout() {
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

		view.selected = selected;
		view.focused = focused;
		view.alpha = alpha;
		for (auto& row : view.children[0]->children) {
			auto item = static_cast<DropDownListItem*>(row.pointer);
			item->size.x = totalSize.x; // ApplyLayout fits the row and its contents to the field height.
			item->position = { 0, totalSize.y - size.y * item->idx };
			item->SetAlphaRecursive(alpha);
		}
		view.UpdateContentPosition({ 0, view.basePos.y + view.dragLimit.y + topOffset });
		view.FillTransRecursive();
		RefPopupDismissArea().UpdateLayout();
		lastScreenMin = g.worldMinXY;
		lastScreenMax = g.worldMaxXY;
		lastMaxPopupHeight = maxPopupHeight;
		return true;
	}

	void DropDownList::PopList() {
		if (IsOpen() || items.Empty() || children.len < 3) return;
		auto keepAlive = WeakFromThis(this).Lock();
		LostFocus();
		auto host = GameBase::instance->GetUIInputRoot(this);
		if (!host || IsOpen() || items.Empty() || children.len < 3) return;
		if (worldScale.x <= 0 || worldScale.y <= 0 || size.x <= 0 || size.y <= 0) return;
		// Drawing order is global even when input is confined to a modal.
		auto root = host;
		while (auto parentNode = root->parent.TryGetPointer()) root = parentNode;
		auto popupZ = z;
		auto findMaxZ = [&](auto&& self, Node* node) -> void {
			popupZ = std::max(popupZ, node->z);
			for (auto& child : node->children) self(self, child.pointer);
		};
		findMaxZ(findMaxZ, root);
		popupZ = std::min(popupZ, std::numeric_limits<int64_t>::max() - 4);
		// A new modal or culling can suspend the owner's input updates.
		// Retire the old layer during layout, before the next input dispatch.
		struct PopupLayer : Node {
			Weak<DropDownList> owner;
			void UpdateLayout() override {
				auto control = owner.Lock();
				if (!control || control->popupLayer.TryGetPointer() != this) return;
				auto host = GameBase::instance->GetUIInputRoot(control.pointer);
				if (!host || host != parent.TryGetPointer()) control->CloseList();
			}
		};
		auto layer = host->Make<PopupLayer>();
		layer->owner = WeakFromThis(this);
		layer->TryRegisterLayoutUpdate();
		layer->scissor.Reset();
		layer->inParentArea = false;
		layer->Init(popupZ);
		popupLayer = layer;
		auto view = layer->Make<ScrollView>();
		view->Init(popupZ + 2, {}, {}, 1, size, { size.x, size.y * items.len }, popupDefaults);
		view->SetMouseWheelSpeed(5.f);
		auto dismiss = layer->Make<Background>();
		dismiss->Init(popupZ + 1, view);
		dismiss->onOutsideClicked = [w = WeakFromThis(this), popup = popupLayer] {
			if (w && w->popupLayer.h == popup.h) w->CloseList();
		};
		for (int32_t i = 0; i < items.len; ++i) {
			auto item = view->MakeContent<DropDownListItem>();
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

	void DropDownList::EnsureSelectedVisible() {
		if (!IsOpen() || selectedIndex < 0) return;
		auto& view = RefPopupScrollView();
		auto pos = view.children[0]->position;
		auto rowTop = totalSize.y - size.y * selectedIndex;
		auto rowBottom = rowTop - size.y;
		if (pos.y + rowTop > view.size.y) pos.y = view.size.y - rowTop;
		else if (pos.y + rowBottom < 0) pos.y = -rowBottom;
		view.UpdateContentPosition(pos);
	}

	void DropDownList::RemovePopup(bool deferRemoval) {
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

	void DropDownList::CloseList() {
		if (!IsOpen()) return;
		auto keepAlive = WeakFromThis(this).Lock();
		RemovePopup();
		if (onPopClosed) { auto callback = onPopClosed; callback(); }
	}

	void DropDownList::ItemCommit(int32_t idx_) {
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

	void DropDownList::TransUpdate() {
		ButtonBase::TransUpdate();
		if (IsOpen()) popupLayoutValid = UpdatePopupLayout();
	}

	int32_t DropDownList::Update() {
		auto keepAlive = WeakFromThis(this).Lock();
		if (IsOpen()) {
			auto& g = *GameBase::instance;
			auto host = g.GetUIInputRoot(this);
			if (!host || host != popupLayer->parent.TryGetPointer() || !popupLayoutValid) CloseList();
			else if ((lastScreenMin != g.worldMinXY || lastScreenMax != g.worldMaxXY
				|| lastMaxPopupHeight != maxPopupHeight) && !UpdatePopupLayout()) CloseList();
		}
		auto result = focused ? ButtonBase::Update() : 1;
		return IsOpen() ? 0 : result;
	}

	DropDownList::~DropDownList() { RemovePopup(true); }

	void DropDownListItem::Init(int64_t z_, Weak<DropDownList> owner_, int32_t idx_) {
		owner = std::move(owner_);
		idx = idx_;
		InitDerived<DropDownListItem>(z_, {}, { 0, 1 }, 1, owner->size);
		auto& marker = *Make<Image>();
		marker.z = z + 1;
		marker.anchor = 0;
		auto& text = *Make<Label>();
		text.z = marker.z;
		text.anchor = 0;
		SetDefaults(owner->itemDefaults);
		text.AssignText(owner->items[idx]);
		text.RebuildGlyphs();
		FillTransRecursive();
	}

	void DropDownListItem::SetAppearance(DropDownListItemDefaults const& cfg) {
		markerColor = cfg.markerColor;
		selectedMarkerColor = cfg.selectedMarkerColor;
		markerSelected = owner && idx == owner->selectedIndex;
		hoverBackgroundBrightness = cfg.hoverBackgroundBrightness;
		auto h = size.y - cfg.paddings.TopBottom();
		auto& marker = RefSelectionMarker();
		marker.position = cfg.paddings.LeftBottom();
		marker.size = h;
		marker.SetFrame(cfg.icon);
		marker.color = markerSelected ? cfg.selectedMarkerColor : cfg.markerColor;
		marker.colorplus = cfg.colorplus;
		auto& text = RefText();
		text.position = marker.position + XY{ h, 0 };
		if (cfg.font) text.txt.bmf = cfg.font;
		text.txt.fontSize = h;
		text.txt.color = cfg.textColor;
		text.txt.colorplus = cfg.colorplus;
		if (!text.txt.text.empty()) text.RebuildGlyphs();
	}

	void DropDownListItem::SetDefaults(DropDownListItemDefaults const& cfg) {
		lastState = UIState::Unknown;
		onStateChanged = cfg.onStateChanged;
		SetAppearance(cfg);
	}

	// The selection marker and pointer highlight are independent.
	void DropDownListItem::ApplyLayout() {
		if (children.len < 2 || !owner) return;
		if (auto dy = owner->size.y - size.y) {
			size.y = owner->size.y;
			RefText().position.x += dy;
			ResizeDropDownParts(RefText(), RefSelectionMarker(), dy);
		}
		if (markerSelected != (idx == owner->selectedIndex)) {
			markerSelected = idx == owner->selectedIndex;
			RefSelectionMarker().color = markerSelected ? selectedMarkerColor : markerColor;
		}
		auto state = !enabled || !owner->enabled ? UIState::Disabled
			: highLight ? UIState::Highlight : UIState::Normal;
		ApplyUIState(*this, lastState, state);
	}

	void DropDownListItem::Draw() {
		if (lastState != UIState::Highlight) return;
		auto brightness = std::clamp(hoverBackgroundBrightness, -1.f, 1.f);
		if (!brightness || !owner || !owner->IsOpen()) return;
		auto& g = *GameBase::instance;
		auto& frame = g.uiTextInputRect;
		if (!frame) return;

		// Keep the popup's nine-slice edges intact, including partially scrolled rows.
		auto lo = worldMinXY, hi = worldMaxXY;
		auto const& panel = owner->RefPopupBackground().s9;
		if (panel.cacheValid) {
			auto const& center = panel.cachedQuads[4];
			lo.x = std::max(lo.x, center.pos.x);
			lo.y = std::max(lo.y, center.pos.y);
			hi.x = std::min(hi.x, center.pos.x + center.texRect.w * center.scale.x);
			hi.y = std::min(hi.y, center.pos.y + center.texRect.h * center.scale.y);
		}
		if (hi.x <= lo.x || hi.y <= lo.y) return;
		auto a = uint8_t(255.f * std::abs(brightness) * std::clamp(alpha, 0.f, 1.f));
		if (!a) return;
		// The default UI blend expects premultiplied white.
		uint8_t rgb = brightness < 0 ? 0 : g.blend[0] == GL_SRC_ALPHA ? 255 : a;
		g.Quad().Draw(frame, frame.uvRect, lo, 0, (hi - lo) / frame.Size(), 0, 1.f, { rgb, rgb, rgb, a });
	}

	void DropDownListItem::SetHighLight(bool enable) {
		if (highLight == enable) return;
		highLight = enable;
		FillTransRecursive();
		if (enable) TryRegisterAutoUpdate();
	}

	int32_t DropDownListItem::OnMouseDown(int32_t btnId_) {
		if (!enabled || !visible || !owner || !owner->enabled) return 0;
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT) return 1;
		pressed = true;
		mouseDownPos = GameBase::instance->mousePos;
		SetToUIHandler(true);
		SetHighLight(true);
		TryRegisterAutoUpdate();
		return 1;
	}

	int32_t DropDownListItem::OnMouseMove() {
		if (!enabled || !visible || !owner || !owner->enabled) return 0;
		auto& g = *GameBase::instance;
		if (pressed && g.uiHandler.TryGetPointer() == this && g.mouse[GLFW_MOUSE_BUTTON_LEFT] && ExceededDragThreshold()) {
			pressed = false;
			SetToUIHandler(false);
			SetHighLight(false);
			owner->RefPopupScrollView().OnDescendantDrag(mouseDownPos);
			return 1;
		}
		if (g.uiHandler && g.uiHandler.TryGetPointer() != this) return 1;
		SetHighLight(true);
		return 1;
	}

	int32_t DropDownListItem::OnMouseUp(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT || !pressed) return 0;
		pressed = false;
		SetToUIHandler(false);
		auto control = owner.Lock();
		if (enabled && visible && control && control->enabled && MousePosInArea()
			&& !ExceededDragThreshold()) control->ItemCommit(idx);
		return 1;
	}

	int32_t DropDownListItem::Update() {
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
