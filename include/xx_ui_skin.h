#pragma once
#include "xx_frame.h"
#include "xx_bmfont.h"

namespace xx {

	struct Node;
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
		float colorplus{ 1.f };
	};

	struct LabelSkin {
		Shared<BMFont> font{};
		float colorplus{ 1.f };
	};

	struct ImageSkin {
		float colorplus{ 1.f };
	};

	struct ButtonSkin {
		NineSliceAppearance background{};
		float colorplus{ 1.f };
	};

	struct LabelButtonSkin {
		NineSliceAppearance background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		float colorplus{ 1.f };
	};

	struct ImageButtonSkin {
		NineSliceAppearance background{};
		float colorplus{ 1.f };
	};

	struct ImageLabelButtonSkin {
		NineSliceAppearance background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		float colorplus{ 1.f };
	};

	struct CheckBoxSkin {
		NineSliceAppearance background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		Frame icon0{}, icon1{};
		float colorplus{ 1.f };
	};

	struct DropDownListSkin {
		NineSliceAppearance background{}, popup{};
		Paddings paddings{};
		Shared<BMFont> font{};
		Frame icon{};
		float colorplus{ 1.f };
	};

	struct DropDownListItemSkin {
		Paddings paddings{};
		Shared<BMFont> font{};
		Frame icon{};
		RGBA8 textColor{};
		RGBA8 markerColor{}, selectedMarkerColor{};
		float colorplus{ 1.f };
	};

	struct SliderSkin {
		NineSliceAppearance background{}, bar{}, block{};
		Paddings paddings{};
		Shared<BMFont> font{};
		float colorplus{ 1.f };
	};

	// Each state owns a complete appearance. Copy normal into dark before customizing it.
	// Disabled takes precedence over selection and focus.
	template<typename T>
	struct InteractionSkin {
		T normal{}, highlight{}, dark{};

		T const& Get(bool enabled, bool highlighted) const {
			return !enabled ? dark : highlighted ? highlight : normal;
		}
	};

	struct ScrollViewSkin {
		NineSliceAppearance background{};
		// Extra space around the viewport background (top, right, bottom, left).
		Paddings backgroundPaddings{};
		float colorplus{ 1.f };

		// Vertical width / horizontal height, in local units.
		float scrollBarWidth{}, scrollBarHeight{};
		// Horizontal / vertical opacity, multiplied by the view's alpha.
		float scrollBarHorizontalAlpha{}, scrollBarVerticalAlpha{};
		// Each bar selects its own normal, highlight or dark appearance.
		NineSliceAppearance scrollBarTrack{}, scrollBarThumb{};
		float scrollBarColorplus{ 1.f };
	};

	struct Skin {
		Scale9Skin scale9{};
		LabelSkin label{};
		ImageSkin image{};
		InteractionSkin<ButtonSkin> button{};
		InteractionSkin<LabelButtonSkin> labelButton{};
		InteractionSkin<ImageButtonSkin> imageButton{};
		InteractionSkin<ImageLabelButtonSkin> imageLabelButton{};
		InteractionSkin<CheckBoxSkin> checkBox{};
		InteractionSkin<DropDownListSkin> dropDownList{};
		InteractionSkin<DropDownListItemSkin> dropDownListItem{};
		InteractionSkin<SliderSkin> slider{};
		InteractionSkin<ScrollViewSkin> scrollView{};

		virtual ~Skin() = default;

		virtual void OnFocus(InteractionNode* node);

		void SkinUpdate(Node* node);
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
