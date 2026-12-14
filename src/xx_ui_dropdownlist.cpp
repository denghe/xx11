#pragma once
#include "xx_ui_dropdownlist.h"
#include "xx_ui_dropdownlist2.h"
#include "xx_gamebase.h"

namespace xx {

	// Both fields snapshot their child inputs here. A popup may be built much later.
	template<typename T>
	static void SetFieldAppearance(T& list, DropDownListDefaults const& cfg) {
		list.RefBackground().size = list.size;
		auto h = list.size.y - cfg.paddings.TopBottom();
		auto& text = list.RefSelectedText();
		text.position = cfg.paddings.LeftBottom();
		if (cfg.font) text.bmf = cfg.font;
		text.fontSize = h;
		text.color = cfg.textColor;
		text.colorplus = cfg.colorplus;
		if (!text.text.empty()) text.RebuildGlyphs();

		auto& arrow = list.RefArrow();
		arrow.position = { list.size.x - cfg.paddings.right, cfg.paddings.bottom };
		arrow.size = h;
		arrow.frame = cfg.icon;
		arrow.color = RGBA8_White;
		arrow.colorplus = cfg.colorplus;
		arrow.RebuildScale();

		list.RefBackground().Set(cfg.background, cfg.colorplus);
		if (list.IsOpen()) list.RefPopupBackground().Set(cfg.popup, cfg.colorplus);
	}

	void DropDownList::SetAppearance(DropDownListDefaults const& cfg) {
		popup = cfg.popup;
		SetFieldAppearance(*this, cfg);
	}

	void DropDownList2::SetAppearance(DropDownListDefaults const& cfg) {
		popupDefaults.background = cfg.popup;
		popupDefaults.colorplus = cfg.colorplus;
		SetFieldAppearance(*this, cfg);
	}

	void DropDownList::SetPopupColor(RGBA8 color) {
		popup.color = color;
		if (IsOpen()) RefPopupBackground().s9.color = color;
	}

	void DropDownList2::SetPopupColor(RGBA8 color) {
		popupDefaults.background.color = color;
		if (IsOpen()) RefPopupBackground().s9.color = color;
	}

	void DropDownList::SetColorplus(float v) {
		RefSelectedText().colorplus = RefArrow().colorplus = RefBackground().s9.colorplus = v;
		if (IsOpen()) RefPopupBackground().s9.colorplus = v;
	}

	void DropDownList2::SetColorplus(float v) {
		RefSelectedText().colorplus = RefArrow().colorplus = RefBackground().s9.colorplus = v;
		popupDefaults.colorplus = v;
		if (IsOpen()) RefPopupBackground().s9.colorplus = v;
	}

	template<typename T>
	static void SetFieldDefaults(T& list, UIDefaults const& defaults) {
		auto const& fallback = defaults.font ? defaults.font : GameBase::instance->uiDefaults.font;
		if (!defaults.dropDownList.font) list.RefSelectedText().bmf = fallback;
		list.SetAppearance(defaults.dropDownList);
		list.itemDefaults = defaults.dropDownListItem;
		if (!list.itemDefaults.font) list.itemDefaults.font = fallback;
		if (list.IsOpen()) {
			for (int32_t i = 0; i < list.items.len; ++i) list.ItemsAt(i)->SetDefaults(list.itemDefaults);
		}
	}

	DropDownList& DropDownList::SetDefaults(UIDefaults const& defaults) {
		lastState = UIState::Unknown;
		onStateChanged = defaults.dropDownList.onStateChanged;
		SetFieldDefaults(*this, defaults);
		return *this;
	}

	DropDownList2& DropDownList2::SetDefaults(UIDefaults const& defaults) {
		lastState = UIState::Unknown;
		onStateChanged = defaults.dropDownList.onStateChanged2;
		// The field styles the popup background. Only the scrollbars have independent states.
		static_cast<ScrollBarDefaults&>(popupDefaults) = defaults.scrollView;
		SetFieldDefaults(*this, defaults);
		if (IsOpen()) RefPopupScrollView().SetDefaults(popupDefaults);
		return *this;
	}

	// Preserve the active state's insets without retaining another copy of its defaults.
	static void ResizeDropDownParts(Label& text, Image& icon, float dy) {
		icon.size += dy;
		icon.RebuildScale();
		text.fontSize += dy;
		text.RebuildGlyphs();
	}

	template<typename T>
	static void ApplyFieldLayout(T& list, UIState& lastState) {
		auto& bg = list.RefBackground();
		if (bg.size != list.size) {
			auto delta = list.size - bg.size;
			bg.size = list.size;
			list.RefArrow().position.x += delta.x;
			if (delta.y) ResizeDropDownParts(list.RefSelectedText(), list.RefArrow(), delta.y);
		}
		ApplyUIState(list, lastState, list.GetState());
	}

	void DropDownList::ApplyLayout() {
		if (children.len < 3) return;
		ApplyFieldLayout(*this, lastState);
		totalSize = { size.x, size.y * items.len };
		if (!IsOpen() || RefPopupBackground().size == totalSize) return;
		RefPopupBackground().size = children[4]->size = totalSize;
		for (auto& row : children[4]->children) {
			auto item = static_cast<DropDownListItem*>(row.pointer);
			item->size.x = size.x;
			item->position.y = totalSize.y - size.y * item->idx;
		}
	}

	void DropDownList2::ApplyLayout() {
		if (children.len < 3) return;
		ApplyFieldLayout(*this, lastState);
	}

	template<typename T>
	static void SetRowAppearance(T& item, DropDownListItemDefaults const& cfg, bool markerSelected) {
		item.hoverBackgroundBrightness = cfg.hoverBackgroundBrightness;
		auto h = item.size.y - cfg.paddings.TopBottom();
		auto& marker = item.RefSelectionMarker();
		marker.position = cfg.paddings.LeftBottom();
		marker.size = h;
		marker.frame = cfg.icon;
		marker.color = markerSelected ? cfg.selectedMarkerColor : cfg.markerColor;
		marker.colorplus = cfg.colorplus;
		marker.RebuildScale();
		auto& text = item.RefText();
		text.position = marker.position + XY{ h, 0 };
		if (cfg.font) text.bmf = cfg.font;
		text.fontSize = h;
		text.color = cfg.textColor;
		text.colorplus = cfg.colorplus;
		if (!text.text.empty()) text.RebuildGlyphs();
	}

	void DropDownListItem::SetAppearance(DropDownListItemDefaults const& cfg) {
		markerColor = cfg.markerColor;
		selectedMarkerColor = cfg.selectedMarkerColor;
		markerSelected = owner && idx == owner->selectedIndex;
		SetRowAppearance(*this, cfg, markerSelected);
	}

	void DropDownList2Item::SetAppearance(DropDownListItemDefaults const& cfg) {
		markerColor = cfg.markerColor;
		selectedMarkerColor = cfg.selectedMarkerColor;
		markerSelected = owner && idx == owner->selectedIndex;
		SetRowAppearance(*this, cfg, markerSelected);
	}

	void DropDownListItem::SetDefaults(DropDownListItemDefaults const& cfg) {
		lastState = UIState::Unknown;
		onStateChanged = cfg.onStateChanged;
		SetAppearance(cfg);
	}

	void DropDownList2Item::SetDefaults(DropDownListItemDefaults const& cfg) {
		lastState = UIState::Unknown;
		onStateChanged = cfg.onStateChanged2;
		SetAppearance(cfg);
	}

	// The selection marker and pointer highlight are independent.
	template<typename T>
	static void ApplyRowLayout(T& item, UIState& lastState, bool& markerSelected, RGBA8 normal, RGBA8 selected) {
		if (item.children.len < 2 || !item.owner) return;
		if (auto dy = item.owner->size.y - item.size.y) {
			item.size.y = item.owner->size.y;
			item.RefText().position.x += dy;
			ResizeDropDownParts(item.RefText(), item.RefSelectionMarker(), dy);
		}
		if (markerSelected != (item.idx == item.owner->selectedIndex)) {
			markerSelected = item.idx == item.owner->selectedIndex;
			item.RefSelectionMarker().color = markerSelected ? selected : normal;
		}
		auto state = !item.enabled || !item.owner->enabled ? UIState::Disabled
			: item.highLight ? UIState::Highlight : UIState::Normal;
		ApplyUIState(item, lastState, state);
	}

	void DropDownListItem::ApplyLayout() {
		ApplyRowLayout(*this, lastState, markerSelected, markerColor, selectedMarkerColor);
	}

	void DropDownList2Item::ApplyLayout() {
		ApplyRowLayout(*this, lastState, markerSelected, markerColor, selectedMarkerColor);
	}

	template<typename T>
	static void DrawRowHover(T& item) {
		auto brightness = std::clamp(item.hoverBackgroundBrightness, -1.f, 1.f);
		if (!brightness || !item.owner || !item.owner->IsOpen()) return;
		auto& g = *GameBase::instance;
		auto& frame = g.uiTextInputRect;
		if (!frame) return;

		// Keep the popup's nine-slice edges intact, including partially scrolled rows.
		auto lo = item.worldMinXY, hi = item.worldMaxXY;
		auto const& panel = item.owner->RefPopupBackground().s9;
		if (panel.cacheValid) {
			auto const& center = panel.cachedQuads[4];
			lo.x = std::max(lo.x, center.pos.x);
			lo.y = std::max(lo.y, center.pos.y);
			hi.x = std::min(hi.x, center.pos.x + center.texRect.w * center.scale.x);
			hi.y = std::min(hi.y, center.pos.y + center.texRect.h * center.scale.y);
		}
		if (hi.x <= lo.x || hi.y <= lo.y) return;
		auto a = uint8_t(255.f * std::abs(brightness) * std::clamp(item.alpha, 0.f, 1.f));
		if (!a) return;
		// The default UI blend expects premultiplied white.
		uint8_t rgb = brightness < 0 ? 0 : g.blend[0] == GL_SRC_ALPHA ? 255 : a;
		g.Quad().Draw(frame, frame.uvRect, lo, 0, (hi - lo) / frame.Size(), 0, 1.f, { rgb, rgb, rgb, a });
	}

	void DropDownListItem::Draw() {
		if (lastState == UIState::Highlight) DrawRowHover(*this);
	}

	void DropDownList2Item::Draw() {
		if (lastState == UIState::Highlight) DrawRowHover(*this);
	}

	DropDownListItem* DropDownList::ItemsAt(int32_t idx_) const {
		assert(children.len == 6);	// While the popup list is open.
		assert(idx_ >= 0 && idx_ < items.len);
		return (DropDownListItem*)children[4]->children[idx_].pointer;
	}

	template<typename T>
	static T& InitField(T& list, UIDefaults const& defaults) {
		auto& label = *list.template Make<Label>();
		label.z = list.z + 1;
		label.anchor = 0;
		auto& arrow = *list.template Make<Image>();
		arrow.z = list.z + 2;
		arrow.anchor = { 1, 0 };
		auto& bg = *list.template Make<Scale9>();
		bg.z = list.z;
		bg.anchor = 0;
		return list.SetDefaults(defaults);
	}

	DropDownList& DropDownList::InitBegin(int64_t z_, XY position_, XY anchor_, XY fixedSize_,
		UIDefaults const& defaults) {
		assert(children.Empty());
		focused = false;
		InitDerived<DropDownList>(z_, position_, anchor_, scale, fixedSize_);
		return InitField(*this, defaults);
	}

	DropDownList2& DropDownList2::InitBegin(int64_t z_, XY position_, XY anchor_, XY fixedSize_,
		UIDefaults const& defaults) {
		RemovePopup();
		SetToUIHandler(false);
		children.Clear();
		focused = pressedInScissor = false;
		InitDerived<DropDownList2>(z_, position_, anchor_, scale, fixedSize_);
		return InitField(*this, defaults);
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
		if (IsOpen() && previous != selectedIndex) {
			if (previous >= 0) ItemsAt(previous)->FillTransRecursive();
			if (selectedIndex >= 0) ItemsAt(selectedIndex)->FillTransRecursive();
		}
	}

	void DropDownList::PopList() {
		if (children.len != 3 || items.Empty()) return;
		auto itemsBorder = Make<Scale9>();
		itemsBorder->enabled = enabled;
		itemsBorder->Init(z + 1000, 0, { 0, 1 }, totalSize, popup, RefBackground().s9.colorplus);
		itemsBorder->inParentArea = false;

		auto itemsContent = Make<Node>();
		itemsContent->Init(z + 1001, 0, { 0, 1 }, 1, totalSize);
		itemsContent->inParentArea = false;

		for (int32_t i = 0; i < items.len; ++i) {
			auto item = itemsContent->Make<DropDownListItem>();
			item->enabled = enabled;
			item->Init(z + 1001, WeakFromThis(this), i, false);
		}

		auto itemsBG = Make<Background>();
		itemsBG->Init(z + 999, itemsContent).onOutsideClicked = [w = WeakFromThis(this), mask = WeakFromThis(itemsBG.pointer)] {
			auto list = w.Lock();
			if (!list || !list->IsOpen() || &list->RefPopupDismissArea() != mask.TryGetPointer()) return;
			list->children.Resize(3);
			if (auto callback = list->onPopClosed) callback();
		};

		if (auto callback = onAfterPop) callback();
	}

	void DropDownList::ItemCommit(int32_t idx_) {
		if (!IsOpen() || !enabled || idx_ < 0 || idx_ >= items.len) return;
		auto keepAlive = WeakFromThis(this).Lock();
		auto changed = selectedIndex != idx_;
		if (changed) {
			selectedIndex = idx_;
			RefSelectedText().SetText(items[idx_]);
		}
		// A close callback may reopen the popup or release the control.
		auto changedCallback = onSelectedIndexChanged;
		RefPopupDismissArea().RequestDismiss();
		if (changed && changedCallback) changedCallback(idx_);
	}


	template<typename T>
	static void InitRow(T& item) {
		auto& marker = *item.template Make<Image>();
		marker.z = item.z + 1;
		marker.anchor = 0;
		auto& text = *item.template Make<Label>();
		text.z = marker.z;
		text.anchor = 0;
		item.SetDefaults(item.owner->itemDefaults);
		text.AssignText(item.owner->items[item.idx]);
		text.RebuildGlyphs();
		item.FillTransRecursive();
	}

	void DropDownList2Item::Init(int64_t z_, Weak<DropDownList2> owner_, int32_t idx_) {
		owner = std::move(owner_);
		idx = idx_;
		InitDerived<DropDownList2Item>(z_, {}, { 0, 1 }, 1, owner->size);
		InitRow(*this);
	}

	void DropDownListItem::Init(int64_t z_, Weak<DropDownList> owner_, int32_t idx_, bool highLight_) {
		assert(typeId == cTypeId);
		z = z_;
		owner = std::move(owner_);
		idx = idx_;
		highLight = highLight_;
		size = owner->size;
		position = { 0, owner->totalSize.y - size.y * idx_ };
		anchor = { 0, 1 };
		FillTrans();

		InitRow(*this);
	}

	void DropDownListItem::SetHighLight(bool b) {
		if (highLight == b) return;
		highLight = b;
		FillTransRecursive();
	}

	int32_t DropDownListItem::OnMouseDown(int32_t btnId_) {
		if (!enabled || !owner || !owner->enabled) return 0;
		if (btnId_ == GLFW_MOUSE_BUTTON_LEFT) owner->ItemCommit(idx);
		return 1;
	}

	int32_t DropDownListItem::OnMouseMove() {
		if (!enabled || !owner->enabled) return 0;
		if (!highLight) {
			SetHighLight(true);
			TryRegisterAutoUpdate();
		}
		return 1;
	}

	int32_t DropDownListItem::Update() {
		if (!MousePosInArea()) {
			SetHighLight(false);
			return 1;
		}
		return 0;
	}
}
