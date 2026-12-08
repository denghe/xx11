#include "pch.h"
#include "scene_ui.h"
#include "scene_ui_helpers.h"

using namespace scene_ui;

void SceneUI::InitCheckBox(xx::Node& page) {
	auto make = [this](xx::Node& parent, xx::XY pos, xx::XY size, bool value, std::string_view text) {
		auto control = parent.Make<xx::CheckBox>();
		control->SetSkin(CompactSkin());
		control->Init(20, pos, gg.a7, size, value).SetText(text);
		control->onValueChanged = [this, name = std::string(text)](int32_t v) {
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
	target->onValueChanged = [this, feedbackWeak](int32_t value) {
		feedbackWeak->SetText(value ? "Option: checked / enabled" : "Option: unchecked / enabled");
		SetStatus(std::format("CheckBox option: {}", value ? "checked" : "unchecked"));
	};
	gate->onValueChanged = [this, targetWeak, feedbackWeak](int32_t value) {
		targetWeak->SetEnabledRecursive(value != 0);
		targetWeak->FillTransRecursive();
		feedbackWeak->SetText(std::format("Option: {} / {}", targetWeak->value ? "checked" : "unchecked",
			value ? "enabled" : "disabled"));
		SetStatus(value ? "CheckBox option enabled" : "CheckBox option disabled; its value is preserved");
	};
}

void SceneUI::InitDropDownList(xx::Node& page) {
	auto make = [this](xx::Node& parent, xx::XY pos, xx::XY size,
		std::initializer_list<char32_t const*> items, int32_t index, std::string_view name) {
		auto control = parent.Make<xx::DropDownList>();
		control->SetSkin(CompactSkin());
		control->InitBegin(40, pos, gg.a7, size);
		for (auto text : items) control->items.Emplace(text);
		control->InitEnd(index);
		auto weak = xx::WeakFromThis(control.pointer);
		control->onSelectedIndexChanged = [this, name = std::string(name)](int32_t selectedIndex) {
			SetStatus(std::format("DropDownList / {}: selected item {}", name, selectedIndex + 1));
		};
		control->onAfterPop = [this, weak] {
			weak->ItemsAt(weak->selectedIndex)->SetHighLight(true);
			SetStatus("DropDownList open: choose an item; outside click or Esc closes the list");
		};
		control->onPopClosed = [this] { SetStatus("DropDownList popup closed"); };
		return control;
	};
	auto normal = Card(page, 0, "Default selection", "Three choices; hover an open row to highlight it.");
	make(*normal, { 20, -90 }, { 280, 48 }, { U"Red", U"Green", U"Blue" }, 0, "color");
	Text(*normal, { 20, -178 }, "280 x 48 / starts on Red", 16);

	auto wide = Card(page, 1, "Wide / preselected", "A wider field with a persistent selected state.");
	auto quality = make(*wide, { 20, -90 }, { 420, 56 }, { U"Low", U"Medium", U"High" }, 1, "quality");
	State(*quality, true, true);
	Text(*wide, { 20, -184 }, "420 x 56 / starts on Medium", 16);

	auto disabled = Card(page, 2, "Disabled state", "Toggle availability while keeping the selection.");
	auto locked = make(*disabled, { 20, -84 }, { 320, 48 }, { U"Automatic", U"Manual" }, 1, "mode");
	State(*locked, false);
	Action(*disabled, { 20, -166 }, "Enable / disable", [this, weak = xx::WeakFromThis(locked.pointer)] {
		weak->SetEnabledRecursive(!weak->enabled);
		weak->FillTransRecursive();
		SetStatus(weak->enabled ? "DropDownList enabled" : "DropDownList disabled; selection preserved");
	});

	auto compact = Card(page, 3, "Compact / programmatic", "Two choices; change the value with a button.");
	auto direction = make(*compact, { 20, -84 }, { 250, 42 }, { U"Horizontal", U"Vertical" }, 0, "direction");
	Action(*compact, { 20, -166 }, "Next item", [this, weak = xx::WeakFromThis(direction.pointer)] {
		auto index = (weak->selectedIndex + 1) % weak->items.len;
		weak->SetSelectedIndex(index);
		SetStatus(std::format("DropDownList::SetSelectedIndex({})", index));
	});
}

void SceneUI::InitSlider(xx::Node& page) {
	auto make = [](xx::Node& parent, xx::XY pos, float height, double value, std::string_view name,
		std::function<std::string(double)> format) {
		auto control = parent.Make<xx::Slider>();
		control->SetSkin(CompactSkin());
		control->valueToString = std::move(format);
		control->Init(20, pos, gg.a7, height, 90, 220, 110, value)(name);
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
