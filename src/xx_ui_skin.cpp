#include "xx_ui_skin.h"
#include "xx_gamebase.h"
#include "xx_ui_button.h"
#include "xx_ui_labelbutton.h"
#include "xx_ui_imagebutton.h"
#include "xx_ui_imagelabelbutton.h"
#include "xx_ui_checkbox.h"
#include "xx_ui_dropdownlist.h"
#include "xx_ui_slider.h"

namespace xx {

	void Skin::OnFocus(InteractionNode* node) {
		auto g = GameBase::instance;
		g->PlayAudio(g->embed.ss_ui_focus);
	}

	void Skin::SkinUpdate(InteractionNode* node) {
		// Focus changes arrive through InteractionNode, so recover the control type.
		if (node->IsBaseOf<Button>()) {
			SkinUpdate(static_cast<Button*>(node));
		}
		else if (node->IsBaseOf<Slider>()) {
			SkinUpdate(static_cast<Slider*>(node));
		}
	}

	void Skin::SkinUpdate(Button* node) {
		if (node->IsBaseOf<LabelButton>()) {
			SkinUpdate(static_cast<LabelButton*>(node));
		}
		else if (node->IsBaseOf<ImageButton>()) {
			SkinUpdate(static_cast<ImageButton*>(node));
		}
		else if (node->IsBaseOf<ImageLabelButton>()) {
			SkinUpdate(static_cast<ImageLabelButton*>(node));
		}
		else if (node->IsBaseOf<CheckBox>()) {
			SkinUpdate(static_cast<CheckBox*>(node));
		}
		else if (node->IsBaseOf<DropDownList>()) {
			SkinUpdate(static_cast<DropDownList*>(node));
		}
		else {
			auto& cfg = (node->selected || node->focused ? button.highlight : button.normal).background;
			node->At<Scale9>(0).Init(node->z, 0, 0, node->size, cfg.frame, cfg.center, cfg.textureScale, cfg.color);
		}
	}

	void Skin::SkinUpdate(LabelButton* node) {
		assert(node->children.len == 2);
		auto& cfg = node->selected || node->focused ? labelButton.highlight : labelButton.normal;
		auto& background = cfg.background;
		auto& label = node->At<Label>(0);
		auto textSize = node->fontSize > 0 ? node->fontSize : node->fixedSize.y - cfg.paddings.TopBottom();
		auto textPosition = label.position - node->textPadding + cfg.paddings.LeftBottom();
		node->textPadding = cfg.paddings.LeftBottom();
		label.Init(node->z + 1, textPosition, label.anchor, textSize, label.color, cfg.font);
		if (node->fixedSize.x > 0) node->size = node->fixedSize;
		else node->size = node->At<Label>(0).GetScaledSize() + cfg.paddings.Total();
		node->At<Scale9>(1).Init(node->z, 0, 0, node->size, background.frame, background.center, background.textureScale, background.color);
		node->FillTransRecursive();
	}

	void Skin::SkinUpdate(ImageButton* node) {
		auto& cfg = (node->selected || node->focused ? imageButton.highlight : imageButton.normal).background;
		node->At<Scale9>(1).Init(node->z, -node->borderWidth, 0, node->size + node->borderWidth * 2, cfg.frame, cfg.center, cfg.textureScale, cfg.color);
	}

	void Skin::SkinUpdate(ImageLabelButton* node) {
		auto& cfg = node->selected || node->focused ? imageLabelButton.highlight : imageLabelButton.normal;
		auto& background = cfg.background;
		if (node->autoMarginLeft) {
			auto& image = node->At<Image>(1);
			node->marginLeft = image.position.x + image.size.x * 0.5f + cfg.paddings.top;
		}
		auto& label = node->At<Label>(0);
		auto textSize = node->fontSize > 0 ? node->fontSize : node->fixedSize.y - cfg.paddings.TopBottom();
		label.Init(node->z + 1, { node->marginLeft, cfg.paddings.bottom }, label.anchor, textSize, label.color, cfg.font);
		if (node->fixedSize.x > 0) node->size = node->fixedSize;
		else node->size = node->At<Label>(0).GetScaledSize() + cfg.paddings.RightTopBottom() + XY{ node->marginLeft, 0 };
		node->At<Scale9>(2).Init(node->z, 0, 0, node->size, background.frame, background.center, background.textureScale, background.color);
		node->FillTransRecursive();
	}

	void Skin::SkinUpdate(CheckBox* node) {
		auto& cfg = node->selected || node->focused ? checkBox.highlight : checkBox.normal;
		auto& label = node->At<Label>(0);
		label.Init(node->z + 1, cfg.paddings.LeftBottom(), 0,
			node->size.y - cfg.paddings.TopBottom(), label.color, cfg.font);
		XY imgSize{ node->size.y - cfg.paddings.TopBottom() };
		node->At<Image>(1).Init(node->z + 2, { node->size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 },
			node->value ? cfg.icon1 : cfg.icon0, imgSize);
		auto& background = cfg.background;
		node->At<Scale9>(2).Init(node->z, 0, 0, node->size, background.frame, background.center, background.textureScale, background.color);
		node->FillTransRecursive();
	}

	void Skin::SkinUpdate(DropDownList* node) {
		auto& cfg = node->selected || node->focused ? dropDownList.highlight : dropDownList.normal;
		auto& label = node->At<Label>(0);
		label.Init(node->z + 1, cfg.paddings.LeftBottom(), 0,
			node->size.y - cfg.paddings.TopBottom(), label.color, cfg.font);
		XY imgSize{ node->size.y - cfg.paddings.TopBottom() };
		node->At<Image>(1).Init(node->z + 2, { node->size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 }, cfg.icon, imgSize);
		auto& background = cfg.background;
		node->At<Scale9>(2).Init(node->z, 0, 0, node->size, background.frame, background.center, background.textureScale, background.color);
		if (node->children.len == 6) {
			auto& popup = cfg.popup;
			node->At<Scale9>(3).SetAppearance(popup.frame, popup.center, popup.textureScale, popup.color);
		}
		node->FillTransRecursive();
	}

	void Skin::SkinUpdate(DropDownListItem* node) {
		auto& cfg = node->highLight ? dropDownListItem.highlight : dropDownListItem.normal;
		XY imgSize{ node->size.y - cfg.paddings.TopBottom() };
		auto markerColor = node->idx == node->owner->selectedIndex ? cfg.selectedMarkerColor : cfg.markerColor;
		node->At<Image>(0).Init(node->z, cfg.paddings.LeftBottom(), 0, cfg.icon, imgSize, true, {}, markerColor);
		node->At<Label>(1).Init(node->z, cfg.paddings.LeftBottom() + XY{ imgSize.x, 0 }, 0,
			imgSize.y, cfg.textColor, cfg.font);
		node->FillTransRecursive();
	}

	void Skin::SkinUpdate(Slider* node) {
		auto& cfg = node->selected || node->focused ? slider.highlight : slider.normal;
		node->ApplyValue(cfg);
		auto& background = cfg.background;
		node->At<Scale9>(4).Init(node->z, 0, 0, node->size, background.frame, background.center, background.textureScale, background.color);
	}

}
