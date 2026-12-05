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
			auto& embed = GameBase::instance->embed;
			auto& cfg = node->selected || node->focused ? embed.cfg_s9bH : embed.cfg_s9bN;
			node->At<Scale9>(0).Init(node->z, 0, 0, node->size, cfg);
		}
	}

	void Skin::SkinUpdate(LabelButton* node) {
		assert(node->children.len == 2);
		auto& embed = GameBase::instance->embed;
		auto& cfg = node->selected || node->focused ? embed.cfg_s9bH : embed.cfg_s9bN;
		if (node->fixedSize.x > 0) node->size = node->fixedSize;
		else node->size = node->At<Label>(0).GetScaledSize() + cfg->paddings.Total();
		node->At<Scale9>(1).Init(node->z, 0, 0, node->size, cfg);
		node->FillTransRecursive();
	}

	void Skin::SkinUpdate(ImageButton* node) {
		auto& embed = GameBase::instance->embed;
		auto& cfg = node->selected || node->focused ? embed.cfg_s9bH : embed.cfg_s9bN;
		node->At<Scale9>(1).Init(node->z, -node->borderWidth, 0, node->size + node->borderWidth * 2, cfg);
	}

	void Skin::SkinUpdate(ImageLabelButton* node) {
		auto& embed = GameBase::instance->embed;
		auto& cfg = node->selected || node->focused ? embed.cfg_s9bH : embed.cfg_s9bN;
		if (node->fixedSize.x > 0) node->size = node->fixedSize;
		else node->size = node->At<Label>(0).GetScaledSize() + cfg->paddings.RightTopBottom() + XY{ node->marginLeft, 0 };
		node->At<Scale9>(2).Init(node->z, 0, 0, node->size, cfg);
		node->FillTransRecursive();
	}

	void Skin::SkinUpdate(CheckBox* node) {
		auto& embed = GameBase::instance->embed;
		auto& cfg = node->selected || node->focused ? embed.cfg_s9bH : embed.cfg_s9bN;
		node->At<Scale9>(2).Init(node->z, 0, 0, node->size, cfg);
	}

	void Skin::SkinUpdate(DropDownList* node) {
		auto& embed = GameBase::instance->embed;
		auto& cfg = node->selected || node->focused ? embed.cfg_s9bH : embed.cfg_s9bN;
		node->At<Scale9>(2).Init(node->z, 0, 0, node->size, cfg);
	}

	void Skin::SkinUpdate(Slider* node) {
		auto& embed = GameBase::instance->embed;
		auto& cfg = node->selected || node->focused ? embed.cfg_s9bH : embed.cfg_s9bN;
		node->At<Scale9>(4).Init(node->z, 0, 0, node->size, cfg);
	}

}
