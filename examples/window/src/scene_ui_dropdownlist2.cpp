#include "pch.h"
#include "scene_ui.h"
#include "scene_ui_helpers.h"

using namespace scene_ui;

void SceneUI::InitDropDownList2(xx::Node& page) {
	auto make = [this](xx::Node& parent, xx::XY pos, int32_t count, int32_t index, std::string_view name) {
		auto control = parent.Make<xx::DropDownList2>();
		control->SetSkin(CompactSkin());
		control->InitBegin(40, pos, gg.a7, { 360, 48 });
		for (int32_t i = 0; i < count; ++i) {
			control->items.Emplace(xx::StringU8ToU32(std::format("Item {:02}", i + 1)));
		}
		control->InitEnd(index);
		auto weak = xx::WeakFromThis(control.pointer);
		control->onSelectedIndexChanged = [this, name = std::string(name)](int32_t selectedIndex) {
			SetStatus(std::format("DropDownList2 / {}: selected item {}", name, selectedIndex + 1));
		};
		control->onAfterPop = [this, weak] {
			SetStatus(std::format("DropDownList2: opens {}, {:.0f}px high; wheel / drag to scroll.",
				weak->popupAbove ? "up" : "down", weak->RefPopupScrollView().size.y));
		};
		control->onPopClosed = [this] { SetStatus("DropDownList2 popup closed"); };
		return control;
	};

	auto longList = Card(page, 0, "Long list / opens down", "Scroll 32 choices with the wheel, drag, or bar.");
	make(*longList, { 20, -90 }, 32, 18, "long list");
	Text(*longList, { 20, -174 }, "Default limit: half the window height.", 16);
	Text(*longList, { 20, -202 }, "Click a row to select; dragging keeps it open.", 16);

	auto capped = Card(page, 1, "Custom height limit", "A shorter menu keeps more of the page visible.");
	auto limited = make(*capped, { 20, -90 }, 16, 0, "height limit");
	limited->maxPopupHeight = 144;
	Action(*capped, { 20, -174 }, "Limit: 96 / 144 px", [this, weak = xx::WeakFromThis(limited.pointer)] {
		weak->CloseList();
		weak->maxPopupHeight = weak->maxPopupHeight == 144 ? 96.f : 144.f;
		SetStatus(std::format("DropDownList2: popup height limited to {:.0f}px.", weak->maxPopupHeight));
	});

	auto bottom = Card(page, 2, "Near the bottom / opens up", "The menu uses the side with more room.");
	Text(*bottom, { 20, -94 }, "Items stay in order from top to bottom.", 16);
	Text(*bottom, { 20, -124 }, "Outside click or Esc closes the popup.", 16);
	make(*bottom, { 20, -166 }, 24, 0, "opens up");

	auto shortList = Card(page, 3, "Short list / availability", "Three choices; selection survives disabling.");
	auto shortControl = make(*shortList, { 20, -84 }, 3, 1, "short list");
	auto smallWeak = xx::WeakFromThis(shortControl.pointer);
	Action(*shortList, { 20, -148 }, "Enable / disable", [this, smallWeak] {
		smallWeak->CloseList();
		smallWeak->SetEnabledRecursive(!smallWeak->enabled);
		smallWeak->FillTransRecursive();
		SetStatus(smallWeak->enabled ? "DropDownList2 enabled" : "DropDownList2 disabled; selection preserved");
	});
	Action(*shortList, { 20, -194 }, "Next item", [this, smallWeak] {
		auto index = (smallWeak->selectedIndex + 1) % smallWeak->items.len;
		smallWeak->SetSelectedIndex(index);
		SetStatus(std::format("DropDownList2::SetSelectedIndex({})", index));
	});
}
