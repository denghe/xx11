#pragma once
#include "xx_node.h"
#include "xx_bmfont.h"

namespace xx {

	struct InteractionNode;
	struct Button;
	struct LabelButton;
	struct ImageButton;
	struct ImageLabelButton;
	struct CheckBox;
	struct DropDownList;
	struct Slider;

	struct ScrollBarConfig {
		// Vertical width / horizontal height, in local units.
		float width{ 12.f }, height{ 12.f };
		// Horizontal / vertical opacity, multiplied by the view's alpha.
		float alpha[2]{ 1.f, 1.f };
		float idleBrightness{ 0.35f }, focusedBrightness{ 1.f }, disabledBrightness{ 0.5f };
		Scale9Config track, thumb;
	};

	struct Skin {
        Shared<BMFont> font;

		Scale9Config
			cfg_s9,
			cfg_s9_button_normal,
			cfg_s9_button_highlight,
			cfg_s9_panel_bg,
			cfg_slider_bar,
			cfg_s9_slider_block;

		ScrollBarConfig cfg_scrollbar;

		Frame checkbox_icon0, checkbox_icon1;
		Frame dropdownlist_icon, dropdownlist_head;

		virtual ~Skin() = default;

		virtual void OnFocus(InteractionNode* node);

		virtual void SkinUpdate(InteractionNode* node);
		virtual void SkinUpdate(Button* node);
		virtual void SkinUpdate(LabelButton* node);
		virtual void SkinUpdate(ImageButton* node);
		virtual void SkinUpdate(ImageLabelButton* node);
		virtual void SkinUpdate(CheckBox* node);
		virtual void SkinUpdate(DropDownList* node);
		virtual void SkinUpdate(Slider* node);
	};

}
