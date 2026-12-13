#include "xx_ui_skin.h"
#include "xx_ui_dropdownlist.h"
#include "xx_ui_dropdownlist2.h"
#include "xx_ui_scrollview.h"

namespace xx {

	void UIDefaults::FillSettings(Shared<BMFont> const& font, RGBA8 fontColor, S9Cfg const& background,
		Paddings const& paddings, float normalColorplus, float highlightColorplus, float darkColorplus,
		S9Cfg const& panel, S9Cfg const& bar, S9Cfg const& block, Frame const& checkbox0,
		Frame const& checkbox1, Frame const& dropdownIcon, Frame const& dropdownHead,
		RGBA8 linkTextColor, float linkUnderlineThickness,
		RGBA8 dropdownItemMarkerColor, RGBA8 dropdownItemSelectedMarkerColor,
		Paddings const& colorPickerPaddings, Paddings const& scrollViewPaddings,
		float scrollBarWidth, float scrollBarHeight,
		float scrollBarHorizontalAlpha, float scrollBarVerticalAlpha, float scrollBarColorplus) {

		this->font = font;

		auto init = [&](auto& states) {
			auto& normal = states.normal;
			if constexpr (requires { normal.font; }) normal.font = font;
			if constexpr (requires { normal.textColor; }) normal.textColor = fontColor;
			if constexpr (requires { normal.background; }) normal.background = background;
			if constexpr (requires { normal.paddings; }) normal.paddings = paddings;
			normal.colorplus = normalColorplus;
		};
		init(labelButton);
		init(link);
		init(imageButton);
		init(imageLabelButton);
		init(checkBox);
		init(dropDownList);
		init(dropDownListItem);
		init(slider);
		init(colorPicker);
		init(textInput);
		init(scrollView);

		// per control parts
		window.background = panel;
		window.colorplus = normalColorplus;
		window.textColor = fontColor;

		link.normal.textColor = linkTextColor;
		link.normal.underlineThickness = linkUnderlineThickness;

		checkBox.normal.icon0 = checkbox0;
		checkBox.normal.icon1 = checkbox1;

		dropDownList.normal.popup = panel;
		dropDownList.normal.icon = dropdownIcon;

		dropDownListItem.normal.icon = dropdownHead;
		dropDownListItem.normal.markerColor = dropdownItemMarkerColor;
		dropDownListItem.normal.selectedMarkerColor = dropdownItemSelectedMarkerColor;

		slider.normal.bar = bar;
		slider.normal.block = block;

		colorPicker.normal.background = panel;
		colorPicker.normal.paddings = colorPickerPaddings;

		auto& sv = scrollView.normal;
		sv.background = panel;
		sv.backgroundPaddings = scrollViewPaddings;
		sv.scrollBarWidth = scrollBarWidth;
		sv.scrollBarHeight = scrollBarHeight;
		sv.scrollBarHorizontalAlpha = scrollBarHorizontalAlpha;
		sv.scrollBarVerticalAlpha = scrollBarVerticalAlpha;
		sv.scrollBarTrack = bar;
		sv.scrollBarThumb = block;
		sv.scrollBarColorplus = scrollBarColorplus;

		// highlight / dark copy normal, only colorplus differs
		auto propagate = [&](auto& states) {
			states.highlight = states.dark = states.normal;
			states.highlight.colorplus = highlightColorplus;
			states.dark.colorplus = darkColorplus;
		};
		propagate(labelButton);
		propagate(link);
		propagate(imageButton);
		propagate(imageLabelButton);
		propagate(checkBox);
		propagate(dropDownList);
		propagate(dropDownListItem);
		propagate(slider);
		propagate(colorPicker);
		propagate(textInput);
		propagate(scrollView);

		// The bar reads its own per-state value, so scale it with each state's colorplus.
		scrollView.normal.scrollBarColorplus = scrollBarColorplus * normalColorplus;
		scrollView.highlight.scrollBarColorplus = scrollBarColorplus * highlightColorplus;
		scrollView.dark.scrollBarColorplus = scrollBarColorplus * darkColorplus;
	}

	std::pair<bool, bool> detail::GetInteractionSkinState(Node const* node) {
		if (node->IsBaseOf<DropDownList2Item>()) {
			auto item = static_cast<DropDownList2Item const*>(node);
			return { item->enabled && item->owner && item->owner->enabled, item->highLight };
		}
		if (node->IsBaseOf<DropDownListItem>()) {
			auto item = static_cast<DropDownListItem const*>(node);
			return { item->enabled && item->owner->enabled, item->highLight };
		}
		if (node->IsBaseOf<ScrollView::ScrollBar>()) {
			auto view = node->parent.TryGetPointer();
			return { node->enabled && (!view || view->enabled), node->focused };
		}
		return { node->enabled, node->selected || node->focused || node->hovered };
	}
}
