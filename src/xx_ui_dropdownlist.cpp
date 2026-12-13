#pragma once
#include "xx_ui_dropdownlist.h"
#include "xx_ui_dropdownlist2.h"
#include "xx_gamebase.h"

namespace xx {

	// Both variants use the same layout, but own their popups differently.
	template<typename T>
	static void ApplyDropDownListLayout(T& list, bool open) {
		if (list.children.len < 3) return;
		auto const& cfg = list.skin->dropDownList.Get(&list);
		auto height = list.size.y - cfg.paddings.TopBottom();
		list.RefSelectedText().Init(list.z + 1, cfg.paddings.LeftBottom(), 0, height, cfg.textColor, cfg.colorplus, cfg.font);
		list.RefArrow().Init(list.z + 2, { list.size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 },
			cfg.icon, XY{ height }, true, {}, RGBA8_White, cfg.colorplus);
		list.RefBackground().Init(list.z, 0, 0, list.size, cfg.background, cfg.colorplus);
		if (open) list.RefPopupBackground().Set(cfg.popup, cfg.colorplus);
	}

	void DropDownList::ApplyLayout() { ApplyDropDownListLayout(*this, children.len == 6); }
	void DropDownList2::ApplyLayout() { ApplyDropDownListLayout(*this, IsOpen()); }

	template<typename T>
	static void ApplyDropDownListItemLayout(T& item) {
		if (item.children.len < 2) return;
		auto const& cfg = item.skin->dropDownListItem.Get(&item);
		XY imgSize{ item.size.y - cfg.paddings.TopBottom() };
		auto markerColor = item.idx == item.owner->selectedIndex ? cfg.selectedMarkerColor : cfg.markerColor;
		item.RefSelectionMarker().Init(item.z, cfg.paddings.LeftBottom(), 0, cfg.icon, imgSize, true, {}, markerColor, cfg.colorplus);
		item.RefText().Init(item.z, cfg.paddings.LeftBottom() + XY{ imgSize.x, 0 }, 0,
			imgSize.y, cfg.textColor, cfg.colorplus, cfg.font);
	}

	void DropDownListItem::ApplyLayout() { ApplyDropDownListItemLayout(*this); }
	void DropDownList2Item::ApplyLayout() { ApplyDropDownListItemLayout(*this); }

	DropDownListItem* DropDownList::ItemsAt(int32_t idx_) const {
		assert(children.len == 6);	// While the popup list is open.
		assert(idx_ >= 0 && idx_ < items.len);
		return (DropDownListItem*)children[4]->children[idx_].pointer;
	}

	// init step 1/2
	DropDownList& DropDownList::InitBegin(int64_t z_, XY position_, XY anchor_, XY fixedSize_) {
		assert(typeId == cTypeId);
		focused = false;
		z = z_;
		position = position_;
		anchor = anchor_;
		size = fixedSize_;
		FillTrans();
		return *this;
	}

	// init step 2/2
	// Populate items with items.Add(...) before calling InitEnd.
	void DropDownList::InitEnd(int32_t selectedIndex_) {
		selectedIndex = selectedIndex_;
		totalSize = { size.x, size.y * items.len };
		auto& states = skin->dropDownList;
		auto& cfg = states.Get(this);
		auto fontSize = size.y - cfg.paddings.TopBottom();
		label = Make<Label>();
		label->Init(z + 1, cfg.paddings.LeftBottom(), 0, fontSize, RGBA8_White, cfg.colorplus, cfg.font).SetText(items[selectedIndex]);
			
		XY imgSize{ size.y - cfg.paddings.TopBottom() };
		XY imgPos{ size.x - cfg.paddings.right, cfg.paddings.bottom };
		Make<Image>()->Init(z + 2, imgPos, {1, 0}, cfg.icon, imgSize);

		Make<Scale9>();
		FillTransRecursive();

		onClicked = [w = WeakFromThis(this)] {
			assert(w);
			w->PopList();
		};
	}

	void DropDownList::SetSelectedIndex(int32_t selectedIndex_) {
		selectedIndex = selectedIndex_;
		label->SetText(items[selectedIndex]);
	}

	void DropDownList::PopList() {
		auto& states = skin->dropDownList;
		auto& cfg = states.Get(this);
		auto& popup = cfg.popup;
		auto itemsBorder = Make<Scale9>();
		itemsBorder->enabled = enabled;
		itemsBorder->Init(z + 1000, 0, { 0, 1 }, totalSize, popup, cfg.colorplus);
		itemsBorder->inParentArea = false;

		auto itemsContent = Make<Node>();
		itemsContent->Init(z + 1001, 0, { 0, 1 }, 1, totalSize);
		itemsContent->inParentArea = false;

		for (int32_t i = 0; i < items.len; ++i) {
			auto item = itemsContent->Make<DropDownListItem>();
			item->SetSkin(skin);
			item->enabled = enabled;
			item->Init(z + 1001, WeakFromThis(this), i, false);
		}

		auto itemsBG = Make<Background>();
		itemsBG->Init(z + 999, itemsContent).onOutsideClicked = [this] {
            if (onPopClosed) onPopClosed();
			children.Resize(3);
		};

		if (onAfterPop) onAfterPop();
	}

	void DropDownList::ItemCommit(int32_t idx_) {
		RefPopupDismissArea().onOutsideClicked();	// unsafe
		if (selectedIndex != idx_) {
			selectedIndex = idx_;
			label->SetText(items[idx_]);
			onSelectedIndexChanged(idx_);
		}
	}


	/*********************************************************************************************/
	/*********************************************************************************************/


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

		Make<Image>();
		Make<Label>();
		FillTransRecursive();
		RefText().SetText(owner->items[idx_]);
	}

	void DropDownListItem::SetHighLight(bool b) {
		if (highLight == b) return;
		highLight = b;
		FillTransRecursive();
	}

	int32_t DropDownListItem::OnMouseDown(int32_t btnId_) {
		assert(owner);
		if (!enabled || !owner->enabled) return 0;
		owner->ItemCommit(idx);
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
