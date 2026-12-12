#pragma once
#include "xx_frame.h"
#include "xx_bmfont.h"

namespace xx {

	struct Node;
	struct InteractionNode;
	struct LabelButton;
	struct Link;
	struct ImageButton;
	struct ImageLabelButton;
	struct CheckBox;
	struct DropDownList;
	struct DropDownListItem;
	struct DropDownList2;
	struct DropDownList2Item;
	struct Slider;
	struct TextInput;
	struct ColorPicker;
	struct Window;

	struct UITaskBarSkin {
		RGBA8 backgroundColor{ 28, 32, 40, 248 };
		RGBA8 borderColor{ 65, 72, 84, 255 };
		RGBA8 hoverColor{ 255, 255, 255, 20 };
		RGBA8 activeColor{ 255, 255, 255, 30 };
		RGBA8 accentColor{ 96, 180, 255, 255 };
		RGBA8 inactiveIndicatorColor{ 145, 151, 162, 255 };
		RGBA8 iconColor{ 205, 222, 242, 255 };
		// height is the bar thickness: height on Top/Bottom, width on Left/Right.
		float height{ 48.f }, buttonSize{ 40.f }, spacing{ 4.f }, padding{ 8.f }, iconSize{ 24.f };
	};

	// Drawing inputs only. Each control owns its layout and appearance values.
	struct S9Cfg {
		Frame frame{};
		XY textureScale{};
		UVRect center{};
		RGBA8 color{ RGBA8_White };
		// Optional outer border; an empty frame disables it for this skin state.
		Frame borderFrame{};
		RGBA8 borderColor{ RGBA8_White };
		// Border thickness ratio (0 ~ n): 1 keeps the source thickness, 0 hides the ring.
		float borderThickness{ 1.f };
	};

	struct UIWindowSkin {
		// One nine-slice image supplies the frame, title bar and content background.
		S9Cfg background{};
		float colorplus{ 1.f };
		// Layout in local units, independent of the image's nine-slice cuts.
		// Top content padding starts below the title bar. Order: top, right, bottom, left.
		Paddings contentPaddings{ 0, 2, 2, 2 };
		Paddings titlePaddings{ 2, 2, 0, 14 };
		float titleHeight{ 44.f }, buttonWidth{ 44.f }, fontSize{ 24.f };
		RGBA8 textColor{ RGBA8_White };
		RGBA8 buttonHoverColor{ 68, 99, 130, 255 };
		RGBA8 closeHoverColor{ 195, 57, 67, 255 };
		RGBA8 modalShadeColor{ 0, 0, 0, 150 };
		// Optional button glyphs. Missing frames keep the built-in drawing for that state.
		// restoreFrame is used when either the minimize or maximize button restores the window.
		Frame minimizeFrame{}, maximizeFrame{}, restoreFrame{}, closeFrame{};
	};

	struct LabelButtonSkin {
		S9Cfg background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		float colorplus{ 1.f };
	};

	struct LinkSkin {
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		float colorplus{ 1.f };
		// Local units; zero thickness disables the underline for this state.
		float underlineThickness{};
		// Gap from the bottom of the glyphs to the top of the underline.
		float underlineOffset{ 2.f };
	};

	struct ImageButtonSkin {
		S9Cfg background{};
		float colorplus{ 1.f };
	};

	struct ImageLabelButtonSkin {
		S9Cfg background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		float colorplus{ 1.f };
	};

	struct CheckBoxSkin {
		S9Cfg background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		Frame icon0{}, icon1{};
		float colorplus{ 1.f };
	};

	struct DropDownListSkin {
		S9Cfg background{}, popup{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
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
		S9Cfg background{}, bar{}, block{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		float colorplus{ 1.f };
	};

	struct ColorPickerSkin {
		S9Cfg background{};
		Paddings paddings{ 12, 12, 12, 12 };
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		RGBA8 borderColor{ RGBA8_Black };
		RGBA8 markerColor{ RGBA8_White }, markerOutlineColor{ RGBA8_Black };
		RGBA8 checkerColor0{ 255, 255, 255, 255 }, checkerColor1{ 204, 204, 204, 255 };
		float colorplus{ 1.f };
	};

	struct TextInputSkin {
		S9Cfg background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White }, placeholderColor{ 160, 160, 160, 255 };
		RGBA8 caretColor{ RGBA8_White }, selectionColor{ 45, 100, 180, 180 };
		float colorplus{ 1.f };
	};

	namespace detail {
		std::pair<bool, bool> GetInteractionSkinState(Node const* node);
	}

	// Each state owns a complete appearance. Copy normal into dark before customizing it.
	// Disabled takes precedence over selection and focus.
	template<typename T>
	struct InteractionSkin {
		T normal{}, highlight{}, dark{};

		T const& Get(Node const* node) const {
			auto [enabled, highlighted] = detail::GetInteractionSkinState(node);
			return !enabled ? dark : highlighted ? highlight : normal;
		}
	};

	struct ScrollViewSkin {
		S9Cfg background{};
		// Extra space around the viewport background (top, right, bottom, left).
		Paddings backgroundPaddings{};
		float colorplus{ 1.f };

		// Vertical width / horizontal height, in local units.
		float scrollBarWidth{}, scrollBarHeight{};
		// Horizontal / vertical opacity, multiplied by the view's alpha.
		float scrollBarHorizontalAlpha{}, scrollBarVerticalAlpha{};
		// Each bar selects its own normal, highlight or dark appearance.
		S9Cfg scrollBarTrack{}, scrollBarThumb{};
		float scrollBarColorplus{ 1.f };
	};

	struct Skin {
		Shared<BMFont> font{};
		InteractionSkin<LabelButtonSkin> labelButton{};
		UIWindowSkin window{};
		UITaskBarSkin taskBar{};
		InteractionSkin<LinkSkin> link{};
		InteractionSkin<ImageButtonSkin> imageButton{};
		InteractionSkin<ImageLabelButtonSkin> imageLabelButton{};
		InteractionSkin<CheckBoxSkin> checkBox{};
		InteractionSkin<DropDownListSkin> dropDownList{};
		InteractionSkin<DropDownListItemSkin> dropDownListItem{};
		InteractionSkin<SliderSkin> slider{};
		InteractionSkin<ColorPickerSkin> colorPicker{};
		InteractionSkin<TextInputSkin> textInput{};
		InteractionSkin<ScrollViewSkin> scrollView{};

		virtual ~Skin() = default;

		// Fill every control's appearance: common fields, per-control parts, then per-state colorplus.
		// highlight and dark copy normal and differ only by colorplus.
		void FillSettings(Shared<BMFont> const& font, RGBA8 fontColor, S9Cfg const& background,
			Paddings const& paddings, float normalColorplus, float highlightColorplus, float darkColorplus,
			S9Cfg const& panel, S9Cfg const& bar, S9Cfg const& block, Frame const& checkbox0,
			Frame const& checkbox1, Frame const& dropdownIcon, Frame const& dropdownHead,
			RGBA8 linkTextColor = { 100, 180, 255, 255 }, float linkUnderlineThickness = 1.f,
			RGBA8 dropdownItemMarkerColor = RGBA8_White, RGBA8 dropdownItemSelectedMarkerColor = RGBA8_Green,
			Paddings const& colorPickerPaddings = { 14, 14, 14, 14 },
			Paddings const& scrollViewPaddings = { 4, 4, 4, 4 },
			float scrollBarWidth = 16.f, float scrollBarHeight = 16.f,
			float scrollBarHorizontalAlpha = 1.f, float scrollBarVerticalAlpha = 1.f,
			float scrollBarColorplus = 0.4f);

		virtual void OnFocus(InteractionNode* node);

		// Called by FillTrans before computing the control's transform.
		// Apply appearance and layout without refreshing the control itself.
		virtual void SkinUpdate(Node* node);
		virtual void SkinUpdate(LabelButton* node);
		virtual void SkinUpdate(Link* node);
		virtual void SkinUpdate(ImageButton* node);
		virtual void SkinUpdate(ImageLabelButton* node);
		virtual void SkinUpdate(CheckBox* node);
		virtual void SkinUpdate(DropDownList* node);
		virtual void SkinUpdate(DropDownListItem* node);
		// Both dropdown variants share dropDownList / dropDownListItem appearance settings.
		virtual void SkinUpdate(DropDownList2* node);
		virtual void SkinUpdate(DropDownList2Item* node);
		virtual void SkinUpdate(Slider* node);
		virtual void SkinUpdate(ColorPicker* node);
		virtual void SkinUpdate(TextInput* node);
	};

}
