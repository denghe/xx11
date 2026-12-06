#pragma once
#include "xx_ui_dropdownlist.h"
#include "xx_ui_label.h"
#include "xx_ui_image.h"
#include "xx_ui_background.h"
#include "xx_gamebase.h"

namespace xx {

	DropDownListItem* DropDownList::ItemsAt(int32_t idx_) const {
		assert(children.len == 6);	// when poped
		assert(idx_ >= 0 && idx_ < items.len);
		return (DropDownListItem*)children[4]->children[idx_].pointer;
	}

	// init step 1/2
	DropDownList& DropDownList::InitBegin(int32_t z_, XY position_, XY anchor_, XY fixedSize_) {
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
	// need items.Add(...
	void DropDownList::InitEnd(int32_t selectedIndex_) {
		selectedIndex = selectedIndex_;
		totalSize = { size.x, size.y * items.len };
		auto& states = skin->dropDownList;
		auto& cfg = states.Get(enabled, selected || focused);
		auto fontSize = size.y - cfg.paddings.TopBottom();
		label = Make<Label>();
		label->Init(z + 1, cfg.paddings.LeftBottom(), 0, fontSize, RGBA8_White, cfg.font)(items[selectedIndex]);
			
		XY imgSize{ size.y - cfg.paddings.TopBottom() };
		XY imgPos{ size.x - cfg.paddings.right, cfg.paddings.bottom };
		Make<Image>()->Init(z + 2, imgPos, {1, 0}, cfg.icon, imgSize);

		Make<Scale9>();
		skin->SkinUpdate(this);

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
		auto& cfg = states.Get(enabled, selected || focused);
		auto& popup = cfg.popup;
		auto itemsBorder = Make<Scale9>();
		itemsBorder->colorplus = cfg.colorplus;
		itemsBorder->enabled = enabled;
		itemsBorder->Init(z + 1000, 0, { 0, 1 }, totalSize, popup.frame, popup.center, popup.textureScale, popup.color);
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
		At<Background>(5).onOutsideClicked();	// unsafe
		if (selectedIndex != idx_) {
			selectedIndex = idx_;
			label->SetText(items[idx_]);
			onSelectedIndexChanged(idx_);
		}
	}


	/*********************************************************************************************/
	/*********************************************************************************************/


	void DropDownListItem::Init(int32_t z_, Weak<DropDownList> owner_, int32_t idx_, bool highLight_) {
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
		skin->SkinUpdate(this);
		At<Label>(1)(owner->items[idx_]);
	}

	void DropDownListItem::SetHighLight(bool b) {
		if (highLight == b) return;
		highLight = b;
		skin->SkinUpdate(this);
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
