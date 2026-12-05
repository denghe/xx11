#pragma once

namespace xx {

	struct InteractionNode;
	struct Button;
	struct LabelButton;
	struct ImageButton;
	struct ImageLabelButton;
	struct CheckBox;
	struct DropDownList;
	struct Slider;

	struct Skin {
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
