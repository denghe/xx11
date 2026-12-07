#include "pch.h"
#include "scene_ui.h"
#include "scene_ui_helpers.h"

using namespace scene_ui;

void SceneUI::InitTextInput(xx::Node& page) {
	auto make = [this](xx::Node& parent, xx::XY pos, xx::XY size) {
		auto control = parent.Make<xx::TextInput>();
		control->SetSkin(CompactSkin());
		control->Init(20, pos, gg.a7, size, 24);
		control->onSubmit = [this](std::string const& text) {
			SetStatus(std::format("TextInput submitted: {}", text));
		};
		return control;
	};

	auto basic = Card(page, 0, "Placeholder / live changes", "Click to type; press Enter to submit.");
	auto input = make(*basic, { 20, -84 }, { 420, 56 });
	input->SetPlaceholder("Type here...");
	auto feedback = Text(*basic, { 20, -174 }, "Characters: 0", 17, colors[2]);
	input->onChanged = [this, weak = xx::WeakFromThis(input.pointer), feedback = xx::WeakFromThis(feedback.pointer)]
		(std::string const&) {
		feedback->SetText(std::format("Characters: {}", weak->GetText32().size()));
		SetStatus("TextInput: text changed; Enter submits the current value.");
	};

	auto unicode = Card(page, 1, "Unicode / selection", "Chinese input, arrow keys and drag selection.");
	auto multilingual = make(*unicode, { 20, -84 }, { 420, 56 });
	multilingual->SetText(U"\u4e2d\u6587 / UTF-32");
	Text(*unicode, { 20, -164 }, "Ctrl+A / C / X / V: select / copy / cut / paste", 16);
	Text(*unicode, { 20, -196 }, "Shift+arrows extends selection. Esc releases focus.", 16);

	auto limits = Card(page, 2, "Maximum length / reset", "At most eight Unicode characters, including paste.");
	auto limited = make(*limits, { 20, -84 }, { 420, 52 });
	limited->SetMaxLength(8).SetPlaceholder("8 characters max");
	Action(*limits, { 20, -174 }, "Reset", [this, weak = xx::WeakFromThis(limited.pointer)] {
		weak->SetTextEx("");
		SetStatus("TextInput: reset the limited field.");
	});
	Action(*limits, { 164, -174 }, "Fill", [this, weak = xx::WeakFromThis(limited.pointer)] {
		weak->SetTextEx("1234567890");
		SetStatus(std::format("TextInput: length limit kept '{}'", weak->GetText()));
	});

	auto states = Card(page, 3, "Read only / disabled", "Read only allows selection and copying.");
	auto readOnly = make(*states, { 20, -84 }, { 420, 48 });
	readOnly->SetText("Read only: select and copy");
	readOnly->readOnly = true;
	auto disabled = make(*states, { 20, -146 }, { 420, 48 });
	disabled->SetText("Disabled: input is blocked");
	State(*disabled, false);
	Text(*states, { 20, -210 }, "Each field keeps its text when focus moves away.", 16);
}
