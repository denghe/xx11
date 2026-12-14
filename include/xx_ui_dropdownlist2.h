#pragma once
#include "xx_ui_dropdownlist.h"
#include "xx_ui_scrollview.h"

namespace xx {

	struct DropDownList2;
	struct DropDownList2Item : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00081111 };
		Weak<DropDownList2> owner;
		int32_t idx{ -1 };
		bool highLight{}, pressed{};
		float hoverBackgroundBrightness{};
		XY mouseDownPos{};
		void (*onStateChanged)(DropDownList2Item&, UIState){};

		void Init(int64_t z_, Weak<DropDownList2> owner_, int32_t idx_);
		void SetDefaults(DropDownListItemDefaults const& cfg);
		void SetAppearance(DropDownListItemDefaults const& cfg);
		void SetColorplus(float v) { RefSelectionMarker().colorplus = RefText().colorplus = v; }
		void ApplyLayout() override;
		void Draw() override;
		void SetHighLight(bool enable);
		Image& RefSelectionMarker() { return At<Image>(0); }
		Label& RefText() { return At<Label>(1); }
		int32_t OnMouseDown(int32_t btnId_) override;
		int32_t OnMouseMove() override;
		int32_t OnMouseUp(int32_t btnId_) override;
		int32_t Update() override;
	private:
		bool markerSelected{};
		RGBA8 markerColor{}, selectedMarkerColor{};
	};

	// DropDownList appearance with a scrollable popup, outside any ancestor clip.
	struct DropDownList2 : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00071111 };
		void (*onStateChanged)(DropDownList2&, UIState){};
		DropDownListItemDefaults itemDefaults;
		ScrollViewDefaults popupDefaults;
		List<std::u32string> items;
		XY totalSize{};
		int32_t selectedIndex{ -1 };
		// Local units. Zero uses half the window height; positive values add a lower cap.
		float maxPopupHeight{};
		bool popupAbove{};
		std::function<void(int32_t)> onSelectedIndexChanged = [](int32_t idx) {
			printf("DropDownList2 selectedIndex = %d\n", idx);
		};
		std::function<void()> onAfterPop;
		std::function<void()> onPopClosed;

		DropDownList2& InitBegin(int64_t z_, XY position_, XY anchor_, XY fixedSize_,
			UIDefaults const& defaults = GameBase::instance->uiDefaults);
		DropDownList2& SetDefaults(UIDefaults const& defaults);
		void SetAppearance(DropDownListDefaults const& cfg);
		void SetColorplus(float v);
		void SetPopupColor(RGBA8 color);
		// Populate items before InitEnd. An empty list has selectedIndex == -1.
		void InitEnd(int32_t selectedIndex_ = 0);
		void ApplyLayout() override;
		void SetSelectedIndex(int32_t selectedIndex_);
		void PopList();
		void CloseList();
		bool IsOpen() const { return bool(popupLayer); }
		void ItemCommit(int32_t idx_);
		DropDownList2Item* ItemsAt(int32_t idx_) const;
		Label& RefSelectedText() { return At<Label>(0); }
		Image& RefArrow() { return At<Image>(1); }
		Scale9& RefBackground() { return At<Scale9>(2); }
		// These references are valid only while IsOpen().
		ScrollView& RefPopupScrollView() const;
		Scale9& RefPopupBackground() const { return RefPopupScrollView().RefBackground(); }
		Background& RefPopupDismissArea() const;
		void TransUpdate() override;
		int32_t OnMouseDown(int32_t btnId_) override;
		int32_t OnMouseMove() override;
		int32_t OnMouseUp(int32_t btnId_) override;
		int32_t Update() override;
		~DropDownList2() override;

	private:
		Weak<Node> popupLayer;
		XY lastScreenMin{}, lastScreenMax{};
		float lastMaxPopupHeight{};
		XY mouseDownPos{};
		bool popupLayoutValid{ true };
		bool UpdatePopupLayout();
		void EnsureSelectedVisible();
		void RemovePopup(bool deferRemoval = false);
	};
}
