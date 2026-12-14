#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"
#include "xx_ui_image.h"
#include "xx_ui_scale9.h"
#include "xx_ui_background.h"

namespace xx {

	struct DropDownList;
	struct DropDownListItem : MouseEventHandlerNode {
		static constexpr uint32_t cTypeId{ 0x00000311 };

		Weak<DropDownList> owner;
		int32_t idx{ -1 };
		bool highLight{};
		float hoverBackgroundBrightness{};
		void (*onStateChanged)(DropDownListItem&, UIState){};

		void Init(int64_t z_, Weak<DropDownList> owner_, int32_t idx_, bool highLight_);
		void SetDefaults(DropDownListItemDefaults const& cfg);
		void SetAppearance(DropDownListItemDefaults const& cfg);
		void SetColorplus(float v) { RefSelectionMarker().colorplus = RefText().colorplus = v; }

		void ApplyLayout() override;
		void Draw() override;
		void SetHighLight(bool enable);

		Image& RefSelectionMarker() { return At<Image>(0); }
		Label& RefText() { return At<Label>(1); }

		virtual int32_t OnMouseDown(int32_t btnId_) override;
		virtual int32_t OnMouseMove() override;
		virtual int32_t Update() override;
	private:
		bool markerSelected{};
		RGBA8 markerColor{}, selectedMarkerColor{};
	};


	struct DropDownList : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00031111 };

		void (*onStateChanged)(DropDownList&, UIState){};
		DropDownListItemDefaults itemDefaults;
		S9Cfg popup{};
		XY totalSize{};
		List<std::u32string> items;
		int32_t selectedIndex{};
		std::function<void(int32_t)> onSelectedIndexChanged = [](int32_t idx) {
			printf("DropDownList selectedIndex = %d\n", idx);
		};

		std::function<void()> onAfterPop;	// Use ItemsAt to access popup items for customization.
		std::function<void()> onPopClosed;
		DropDownListItem* ItemsAt(int32_t idx_) const;

		// init step 1/2
		DropDownList& InitBegin(int64_t z_, XY position_, XY anchor_, XY fixedSize_,
			UIDefaults const& defaults = GameBase::instance->uiDefaults);
		DropDownList& SetDefaults(UIDefaults const& defaults);
		void SetAppearance(DropDownListDefaults const& cfg);
		void SetColorplus(float v);
		void SetPopupColor(RGBA8 color);
		// init step 2/2
		// Populate items with items.Add(...) before calling InitEnd.
		void InitEnd(int32_t selectedIndex_ = 0);
		void ApplyLayout() override;

		Label& RefSelectedText() { return At<Label>(0); }
		Image& RefArrow() { return At<Image>(1); }
		Scale9& RefBackground() { return At<Scale9>(2); }
		// These popup children exist only while the list is open.
		Scale9& RefPopupBackground() { return At<Scale9>(3); }
		Background& RefPopupDismissArea() { return At<Background>(5); }

		void SetSelectedIndex(int32_t selectedIndex_);
		bool IsOpen() const { return children.len == 6; }
		void PopList();
		void ItemCommit(int32_t idx_);
	};

}
