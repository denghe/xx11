#pragma once
#include "xx_frame.h"
#include "xx_bmfont.h"

namespace xx {

	struct InteractionNode;
	struct Button;
	struct LabelButton;
	struct ImageButton;
	struct ImageLabelButton;
	struct CheckBox;
	struct DropDownList;
	struct DropDownListItem;
	struct Slider;

	// Drawing inputs only. Each control owns its layout and appearance values.
	struct NineSliceAppearance {
		Frame frame{};
		XY textureScale{};
		UVRect center{};
		RGBA8 color{};
	};

	struct Scale9Skin {
		NineSliceAppearance background{};
	};

	struct LabelSkin {
		Shared<BMFont> font{};
	};

	struct LayouterSkin {
		Shared<BMFont> font{};
	};

	struct ButtonSkin {
		NineSliceAppearance background{};
	};

	struct LabelButtonSkin {
		NineSliceAppearance background{};
		Paddings paddings{};
		Shared<BMFont> font{};
	};

	struct ImageButtonSkin {
		NineSliceAppearance background{};
	};

	struct ImageLabelButtonSkin {
		NineSliceAppearance background{};
		Paddings paddings{};
		Shared<BMFont> font{};
	};

	struct CheckBoxSkin {
		NineSliceAppearance background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		Frame icon0{}, icon1{};
	};

	struct DropDownListSkin {
		NineSliceAppearance background{}, popup{};
		Paddings paddings{};
		Shared<BMFont> font{};
		Frame icon{};
	};

	struct DropDownListItemSkin {
		Paddings paddings{};
		Shared<BMFont> font{};
		Frame icon{};
		RGBA8 textColor{};
		RGBA8 markerColor{}, selectedMarkerColor{};
	};

	struct SliderSkin {
		NineSliceAppearance background{}, bar{}, block{};
		Paddings paddings{};
		Shared<BMFont> font{};
	};

	// Each mouse interaction state owns a complete appearance and layout.
	template<typename T>
	struct InteractionSkin {
		T normal{}, highlight{};
	};

	struct ScrollBarAppearance {
		NineSliceAppearance track{}, thumb{};
	};

	struct ScrollBarConfig {
		// Vertical width / horizontal height, in local units.
		float width{}, height{};
		// Horizontal / vertical opacity, multiplied by the view's alpha.
		float horizontalAlpha{}, verticalAlpha{};
		float idleBrightness{}, focusedBrightness{}, disabledBrightness{};
		ScrollBarAppearance normal{}, highlight{};
	};

	struct ScrollViewSkin {
		NineSliceAppearance background{};
		// Extra space around the viewport background (top, right, bottom, left).
		Paddings backgroundPaddings{};
		ScrollBarConfig scrollbar{};
	};

	struct Skin {
		Scale9Skin scale9{};
		LabelSkin label{};
		LayouterSkin layouter{};
		InteractionSkin<ButtonSkin> button{};
		InteractionSkin<LabelButtonSkin> labelButton{};
		InteractionSkin<ImageButtonSkin> imageButton{};
		InteractionSkin<ImageLabelButtonSkin> imageLabelButton{};
		InteractionSkin<CheckBoxSkin> checkBox{};
		InteractionSkin<DropDownListSkin> dropDownList{};
		InteractionSkin<DropDownListItemSkin> dropDownListItem{};
		InteractionSkin<SliderSkin> slider{};
		ScrollViewSkin scrollView{};

		virtual ~Skin() = default;

		virtual void OnFocus(InteractionNode* node);

		virtual void SkinUpdate(InteractionNode* node);
		virtual void SkinUpdate(Button* node);
		virtual void SkinUpdate(LabelButton* node);
		virtual void SkinUpdate(ImageButton* node);
		virtual void SkinUpdate(ImageLabelButton* node);
		virtual void SkinUpdate(CheckBox* node);
		virtual void SkinUpdate(DropDownList* node);
		virtual void SkinUpdate(DropDownListItem* node);
		virtual void SkinUpdate(Slider* node);
	};

}
