#include "pch.h"
#include "scene_ui.h"
#include "scene_ui_helpers.h"

using namespace scene_ui;

void SceneUI::InitCheckBox(xx::Node& page) {
	auto make = [this](xx::Node& parent, xx::XY pos, xx::XY size, bool value, std::string_view text) {
		auto control = CheckBoxRow(parent, 20, pos, gg.a7, size, value, text, Compact(gg.uiDefaults.labelButton));
		control->onValueChanged = [this, name = std::string(text)](bool v) {
			SetStatus(std::format("CheckBox / {}: {}", name, v ? "checked" : "unchecked"));
		};
		return control;
	};
	auto binary = Card(page, 0, "Checked / unchecked", "Two starting values; click either to toggle.");
	make(*binary, { 20, -92 }, { 200, 48 }, false, "Unchecked");
	make(*binary, { 240, -92 }, { 200, 48 }, true, "Checked");
	Text(*binary, { 20, -174 }, "The icon follows the value independently of hover.", 16);

	auto states = Card(page, 1, "Interaction states", "Selection, disabled off, and disabled on.");
	auto selected = make(*states, { 20, -84 }, { 200, 48 }, true, "Selected");
	State(*selected, true, true);
	auto disabledOff = make(*states, { 240, -84 }, { 200, 48 }, false, "Locked off");
	State(*disabledOff, false);
	auto disabledOn = make(*states, { 240, -148 }, { 200, 48 }, true, "Locked on");
	State(*disabledOn, false);
	Text(*states, { 20, -158 }, "Persistent", 16);
	Text(*states, { 20, -182 }, "highlight", 16);

	auto sizes = Card(page, 2, "Size / text scale", "Fixed dimensions also set the label and icon size.");
	make(*sizes, { 20, -96 }, { 170, 42 }, false, "Small");
	make(*sizes, { 228, -96 }, { 210, 62 }, true, "Large");
	Text(*sizes, { 20, -182 }, "170 x 42", 16);
	Text(*sizes, { 228, -182 }, "210 x 62", 16);

	auto live = Card(page, 3, "Enable / disable", "The right checkbox controls the left one.");
	auto target = make(*live, { 20, -92 }, { 200, 48 }, true, "Option");
	auto gate = make(*live, { 240, -92 }, { 200, 48 }, true, "Enabled");
	auto feedback = Text(*live, { 20, -174 }, "Option: checked / enabled", 17, colors[2]);
	auto targetWeak = xx::WeakFromThis(target.pointer);
	auto feedbackWeak = xx::WeakFromThis(feedback.pointer);
	target->onValueChanged = [this, feedbackWeak](bool value) {
		feedbackWeak->SetText(value ? "Option: checked / enabled" : "Option: unchecked / enabled");
		SetStatus(std::format("CheckBox option: {}", value ? "checked" : "unchecked"));
	};
	gate->onValueChanged = [this, targetWeak, feedbackWeak](bool value) {
		targetWeak->SetEnabledRecursive(value);
		targetWeak->FillTransRecursive();
		feedbackWeak->SetText(std::format("Option: {} / {}", targetWeak->value ? "checked" : "unchecked",
			value ? "enabled" : "disabled"));
		SetStatus(value ? "CheckBox option enabled" : "CheckBox option disabled; its value is preserved");
	};
}

void SceneUI::InitDropDownList(xx::Node& page) {
	auto make = [this](xx::Node& parent, xx::XY pos, xx::XY size, std::string_view name) {
		auto control = parent.Make<xx::DropDownList>();
		control->InitBegin(40, pos, gg.a7, size, CompactListDefaults());
		control->onSelectedIndexChanged = [this, name = std::string(name)](int32_t selectedIndex) {
			SetStatus(std::format("DropDownList / {} selected item {}", name, selectedIndex + 1));
		};
		control->onAfterPop = [this, weak = xx::WeakFromThis(control.pointer)] {
			SetStatus(std::format("Popup opens {} at {:.0f}px high. Click outside or press Esc to close.",
				weak->popupAbove ? "up" : "down", weak->RefPopupScrollView().size.y));
		};
		control->onPopClosed = [this] { SetStatus("DropDownList popup closed"); };
		return control;
	};
	auto numbered = [&](xx::Node& parent, xx::XY pos, int32_t count, int32_t index, std::string_view name) {
		auto control = make(parent, pos, { 360, 48 }, name);
		for (int32_t i = 0; i < count; ++i) {
			control->items.Emplace(xx::StringU8ToU32(std::format("Item {:02}", i + 1)));
		}
		control->InitEnd(index);
		return control;
	};

	auto shortList = Card(page, 0, "Short list", "Choose a color or cycle through all three.");
	auto color = make(*shortList, { 20, -84 }, { 280, 48 }, "color");
	color->items.Add(U"Red", U"Green", U"Blue");
	color->InitEnd();
	Action(*shortList, { 20, -166 }, "Next item", [this, weak = xx::WeakFromThis(color.pointer)] {
		auto index = (weak->selectedIndex + 1) % weak->items.len;
		weak->SetSelectedIndex(index);
		SetStatus(std::format("DropDownList::SetSelectedIndex({})", index));
	});

	auto longList = Card(page, 1, "Long list / opens down", "Scroll 32 choices with the wheel, drag, or bar.");
	auto selected = numbered(*longList, { 20, -90 }, 32, 18, "long list");
	State(*selected, true, true);
	Text(*longList, { 20, -174 }, "The menu uses up to half the window height.", 16);
	Text(*longList, { 20, -202 }, "Drag to scroll without selecting a row.", 16);

	auto capped = Card(page, 2, "Height limit / opens up", "Switch between two and three visible rows.");
	auto limited = numbered(*capped, { 20, -166 }, 16, 0, "height limit");
	limited->maxPopupHeight = 144;
	Action(*capped, { 20, -90 }, "Limit 96 / 144 px", [this, weak = xx::WeakFromThis(limited.pointer)] {
		weak->CloseList();
		weak->maxPopupHeight = weak->maxPopupHeight == 144 ? 96.f : 144.f;
		SetStatus(std::format("Popup height limited to {:.0f}px.", weak->maxPopupHeight));
	});

	auto disabled = Card(page, 3, "Disabled state", "Toggle availability while keeping the selection.");
	auto locked = make(*disabled, { 20, -84 }, { 320, 48 }, "mode");
	locked->items.Add(U"Automatic", U"Manual");
	locked->InitEnd(1);
	State(*locked, false);
	Action(*disabled, { 20, -166 }, "Enable / disable", [this, weak = xx::WeakFromThis(locked.pointer)] {
		weak->CloseList();
		weak->SetEnabledRecursive(!weak->enabled);
		weak->FillTransRecursive();
		SetStatus(weak->enabled ? "DropDownList enabled" : "DropDownList disabled. Selection preserved.");
	});
}

void SceneUI::InitSlider(xx::Node& page) {
	auto make = [](xx::Node& parent, xx::XY pos, float height, double value, std::string_view name,
		std::function<std::string(double)> format) {
		auto control = parent.Make<xx::Slider>();
		control->valueToString = std::move(format);
		control->Init(20, pos, gg.a7, height, 90, 220, 110, value, Compact(gg.uiDefaults.slider))(name);
		return control;
	};
	auto percent = [](double value) { return std::format("{:.0f}%", value * 100); };
	auto live = Card(page, 0, "Live callback", "Drag the handle; feedback changes as it moves.");
	auto liveFeedback = Text(*live, { 20, -174 }, "Last callback: waiting", 17, colors[2]);
	auto liveSlider = make(*live, { 20, -92 }, 48, 0.25, "Live", percent);
	liveSlider->callbackWhenBlockMoving = true;
	liveSlider->onChanged = [this, feedback = xx::WeakFromThis(liveFeedback.pointer)](double value) {
		feedback->SetText(std::format("Last callback: {:.1f}%", value * 100));
		SetStatus(std::format("Slider live callback: {:.1f}%", value * 100));
	};

	auto commit = Card(page, 1, "Release callback", "The value moves live; the callback waits for release.");
	auto commitFeedback = Text(*commit, { 20, -174 }, "Last callback: waiting", 17, colors[1]);
	auto commitSlider = make(*commit, { 20, -92 }, 48, 0.75, "End", percent);
	commitSlider->onChanged = [this, feedback = xx::WeakFromThis(commitFeedback.pointer)](double value) {
		feedback->SetText(std::format("Last callback: {:.1f}%", value * 100));
		SetStatus(std::format("Slider release callback: {:.1f}%", value * 100));
	};

	auto mapped = Card(page, 2, "Custom range / presets", "A selected slider maps its value to 0..240 pixels.");
	auto size = make(*mapped, { 20, -84 }, 48, 0.5, "Size",
		[](double value) { return std::format("{:.0f} px", value * 240); });
	size->callbackWhenBlockMoving = true;
	size->onChanged = [this](double value) { SetStatus(std::format("Slider size: {:.0f} px", value * 240)); };
	State(*size, true, true);
	for (int32_t i = 0; i < 3; ++i) {
		Action(*mapped, { 20.f + i * 140.f, -174 }, std::format("{} px", i * 120),
			[weak = xx::WeakFromThis(size.pointer), i] { weak->SetValueEx(i * 0.5); });
	}

	auto limits = Card(page, 3, "Limits / disabled", "Compare the two endpoints and the disabled look.");
	auto minimum = make(*limits, { 20, -84 }, 42, 0, "Min", percent);
	minimum->onChanged = [this](double value) { SetStatus(std::format("Slider minimum sample: {:.0f}%", value * 100)); };
	auto maximum = make(*limits, { 20, -146 }, 42, 1, "Max", percent);
	State(*maximum, false);
	Text(*limits, { 20, -204 }, "Top: enabled, 0% / bottom: disabled, 100%", 16);
}
