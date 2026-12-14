#include "pch.h"
#include "scene_ui.h"
#include "scene_ui_helpers.h"

namespace {
	using namespace scene_ui;

	float ButtonBrightness(xx::UIState state) {
		using enum xx::UIState;
		return state == Disabled ? .5f : state == Highlight ? 3.5f : 1.f;
	}

	// Assemble the parts before the initial state callback runs.
	xx::Shared<xx::Button> PlainButton(xx::Node& parent, xx::XY pos, xx::XY size,
		std::string_view caption, std::function<void()> onClick, int32_t z = 20) {
		auto button = parent.Make<xx::Button>();
		button->BeginInit(z, pos, gg.a7, size);
		auto const& cfg = gg.uiDefaults.labelButton;
		button->Make<xx::Scale9>()->Init(z, 0, 0, size, cfg.background);
		button->Make<xx::Label>()->Init(z + 1, size * .5f, gg.a5, 18, cfg.textColor, 1, cfg.font).SetText(caption);
		button->onStateChanged = [](xx::Button& b, xx::UIState state) {
			b.At<xx::Scale9>(0).s9.colorplus = b.At<xx::Label>(1).colorplus = ButtonBrightness(state);
		};
		button->Commit().onClicked = std::move(onClick);
		return button;
	}

	xx::Shared<xx::Button> ButtonWithIcon(xx::Node& parent, xx::XY pos, float side,
		float border, xx::Frame const& frame, std::function<void()> onClick) {
		auto button = parent.Make<xx::Button>();
		button->BeginInit(20, pos, gg.a7, { side, side });
		button->Make<xx::Scale9>()->Init(20, -border, 0, button->size + border * 2, gg.uiDefaults.labelButton.background);
		button->Make<xx::Image>()->Init(21, 0, 0, frame, button->size);
		button->onStateChanged = [](xx::Button& b, xx::UIState state) {
			b.At<xx::Scale9>(0).s9.colorplus = b.At<xx::Image>(1).colorplus = ButtonBrightness(state);
		};
		button->Commit().onClicked = std::move(onClick);
		return button;
	}

	xx::Shared<xx::LabelButton> LabelButtonWithIcon(xx::Node& parent, xx::XY pos,
		std::string_view caption, xx::Frame const& frame, xx::XY size = { 0, 44 }, float iconSize = 28) {
		auto button = parent.Make<xx::LabelButton>();
		auto cfg = Compact(gg.uiDefaults.labelButton);
		xx::XY center{ 28, size.y * .5f };
		cfg.paddings.left = center.x + iconSize * .5f + 12;
		cfg.onStateChanged = [](xx::LabelButton& b, xx::UIState state) {
			auto v = ButtonBrightness(state);
			b.SetColorplus(v);
			b.At<xx::Image>(2).colorplus = v;
		};
		button->BeginInit(20, pos, gg.a7, size).SetDefaults(cfg);
		button->Make<xx::Image>()->Init(21, center, gg.a5, frame, { iconSize, iconSize });
		button->SetTextFTR(caption);
		return button;
	}

	void SwapIcon(xx::Image& icon, bool gear) {
		icon.frame = gear ? gg.tp_base.ui_gear : gg.tp_base.ui_heart;
		icon.RebuildScale();
	}
}

void SceneUI::InitButton(xx::Node& page) {
	using namespace scene_ui;
	auto sizes = Card(page, 0, "Explicit dimensions", "Button with a custom background and label.");
	PlainButton(*sizes, { 20, -88 }, { 120, 44 }, "120 x 44", [this] {
		SetStatus("Button: compact 120 x 44 clicked");
	});
	PlainButton(*sizes, { 20, -154 }, { 280, 64 }, "280 x 64", [this] {
		SetStatus("Button: wide 280 x 64 clicked");
	});

	auto states = Card(page, 1, "Appearance states", "Hover an enabled sample to see focus.");
	constexpr std::array<char const*, 3> captions{ "Normal", "Selected", "Disabled" };
	for (int32_t i = 0; i < 3; ++i) {
		auto button = PlainButton(*states, { 20.f + i * 140.f, -100 }, { 120, 60 }, captions[i], [this, i] {
			SetStatus(std::format("Button: {} sample clicked", i ? "selected" : "normal"));
		});
		State(*button, i != 2, i == 1);
	}
	Text(*states, { 20, -190 }, "Disabled samples ignore pointer input.", 16);

	auto interactive = Card(page, 2, "Change state", "Enablement and selection are independent.");
	auto target = PlainButton(*interactive, { 20, -92 }, { 180, 66 }, "Click me", [this] {
		SetStatus(std::format("Button: {} clicks", ++clicks));
	});
	auto weak = xx::WeakFromThis(target.pointer);
	Action(*interactive, { 224, -92 }, "Enable / disable", [this, weak] {
		State(*weak, !weak->enabled, weak->selected);
		SetStatus(std::format("Button: enabled = {}", weak->enabled));
	});
	Action(*interactive, { 224, -152 }, "Select / clear", [this, weak] {
		State(*weak, weak->enabled, !weak->selected);
		SetStatus(std::format("Button: selected = {}", weak->selected));
	});
	Text(*interactive, { 20, -202 }, "State is retained when switching pages.", 16);

	auto overlap = Card(page, 3, "Overlapping hit areas", "The higher z wins in the shared area.");
	PlainButton(*overlap, { 20, -92 }, { 210, 64 }, "Lower z", [this] {
		SetStatus("Button overlap: lower z clicked in its exposed area");
	});
	auto upper = PlainButton(*overlap, { 164, -136 }, { 240, 64 }, "Higher z", [this] {
		SetStatus("Button overlap: higher z received the click");
	}, 30);
	State(*upper, true, true);
}

void SceneUI::InitLabelButton(xx::Node& page) {
	using namespace scene_ui;
	auto automatic = Card(page, 0, "Automatic width", "Text size and padding determine the bounds.");
	Action(*automatic, { 20, -88 }, "Short", [this] { SetStatus("LabelButton: short automatic width"); });
	Action(*automatic, { 150, -88 }, "A longer label", [this] { SetStatus("LabelButton: longer automatic width"); });
	auto alternate = automatic->Make<xx::LabelButton>();
	auto alternateCfg = Compact(gg.uiDefaults.labelButton);
	alternateCfg.font = gg.font2;
	alternate->BeginInit(20, { 20, -158 }, gg.a7, gg.font2->fontSize).SetDefaults(alternateCfg)
		.SetTextFTR("Second font").onClicked = [this] {
		SetStatus("LabelButton: alternate font");
	};

	auto fixed = Card(page, 1, "Fixed dimensions", "Stable bounds with two height configurations.");
	for (int32_t i = 0; i < 2; ++i) {
		auto button = fixed->Make<xx::LabelButton>();
		button->BeginInit(20, { 20, -88.f - i * 70.f }, gg.a7, i ? xx::XY{ 400, 58 } : xx::XY{ 220, 48 })
			.SetDefaults(Compact(gg.uiDefaults.labelButton)).SetTextFTR(i ? "Wide fixed size" : "220 x 48").onClicked = [this, i] {
			SetStatus(std::format("LabelButton: fixed {} x {}", i ? 400 : 220, i ? 58 : 48));
		};
	}

	auto states = Card(page, 2, "Appearance states", "Normal, persistent selection and disabled.");
	constexpr std::array<char const*, 3> captions{ "Normal", "Selected", "Disabled" };
	for (int32_t i = 0; i < 3; ++i) {
		auto button = Action(*states, { 20.f + i * 140.f, -104 }, captions[i], [this, i] {
			SetStatus(std::format("LabelButton: {} sample clicked", i ? "selected" : "normal"));
		});
		State(*button, i != 2, i == 1);
	}
	Text(*states, { 20, -186 }, "Hover highlights the complete control.", 16);

	auto dynamic = Card(page, 3, "Dynamic label", "Click the sample or replace its text below.");
	auto sample = Action(*dynamic, { 20, -88 }, "Click: 0", {});
	auto weak = xx::WeakFromThis(sample.pointer);
	sample->onClicked = [this, weak, count = 0]() mutable {
		weak->SetTextFTR(std::format("Click: {}", ++count));
		SetStatus("LabelButton: text and automatic width updated");
	};
	Action(*dynamic, { 20, -162 }, "Long label", [this, weak] {
		weak->SetTextFTR("A much longer label");
		SetStatus("LabelButton: expanded to fit its new text");
	});
	Action(*dynamic, { 214, -162 }, "Short label", [this, weak] {
		weak->SetTextFTR("Short");
		SetStatus("LabelButton: reduced to fit its new text");
	});
}

void SceneUI::InitLink(xx::Node& page) {
	using namespace scene_ui;
	auto make = [](xx::Node& parent, xx::XY pos, std::string_view caption,
		std::function<void()> onClick, float fontSize = 22.f) {
		auto link = parent.Make<xx::Link>();
		link->Init(20, pos, gg.a7, fontSize).SetTextFTR(caption).onClicked = std::move(onClick);
		return link;
	};

	auto states = Card(page, 0, "Text states", "Normal, highlighted and disabled text.");
	constexpr std::array<char const*, 3> captions{ "Normal", "Highlighted", "Disabled" };
	for (int32_t i = 0; i < 3; ++i) {
		auto link = make(*states, { 20.f + i * 145.f, -104 }, captions[i], [this, i] {
			SetStatus(std::format("Link: {} sample clicked", i == 1 ? "highlighted" : "normal"));
		});
		State(*link, i != 2, i == 1);
	}
	Text(*states, { 20, -174 }, "Hover adds a highlight and an underline.", 16);
	Text(*states, { 20, -202 }, "Disabled links ignore clicks.", 16);

	auto actions = Card(page, 1, "Hover and click", "Hover to underline; click to show an action.");
	auto feedback = Text(*actions, { 20, -194 }, "Click either link to begin.", 17, colors[2]);
	auto feedbackWeak = xx::WeakFromThis(feedback.pointer);
	make(*actions, { 20, -90 }, "Show details", [this, feedbackWeak] {
		feedbackWeak->SetText("Details: a link changes its text appearance.");
		SetStatus("Link: details shown in the card");
	});
	make(*actions, { 20, -142 }, "Say hello", [this, feedbackWeak] {
		feedbackWeak->SetText("Hello from Link!");
		SetStatus("Link: greeting shown in the card");
	});

	auto counter = Card(page, 2, "Click counter", "Click to update the caption and its width.");
	auto sample = make(*counter, { 20, -100 }, "Clicks: 0", {}, 28);
	auto sampleWeak = xx::WeakFromThis(sample.pointer);
	sample->onClicked = [this, sampleWeak, count = 0]() mutable {
		sampleWeak->SetTextFTR(std::format("Clicks: {}", ++count));
		SetStatus(std::format("Link: counter clicked {} times", count));
	};
	Text(*counter, { 20, -174 }, "The caption shows the click count.", 16);
	Text(*counter, { 20, -202 }, "The last event also appears below.", 16);

	auto interactive = Card(page, 3, "Change state", "Toggle availability and persistent highlight.");
	auto target = make(*interactive, { 20, -90 }, "Try this link", [this] {
		SetStatus("Link: enabled target clicked");
	}, 24);
	auto targetWeak = xx::WeakFromThis(target.pointer);
	auto stateText = Text(*interactive, { 20, -140 }, "Enabled / normal", 17, colors[2]);
	auto stateWeak = xx::WeakFromThis(stateText.pointer);
	make(*interactive, { 20, -190 }, "Enable / disable", [this, targetWeak, stateWeak] {
		State(*targetWeak, !targetWeak->enabled, targetWeak->selected);
		stateWeak->SetText(std::format("{} / {}", targetWeak->enabled ? "Enabled" : "Disabled",
			targetWeak->selected ? "highlighted" : "normal"));
		SetStatus(std::format("Link: enabled = {}", targetWeak->enabled));
	}, 20);
	make(*interactive, { 242, -190 }, "Highlight / clear", [this, targetWeak, stateWeak] {
		State(*targetWeak, targetWeak->enabled, !targetWeak->selected);
		stateWeak->SetText(std::format("{} / {}", targetWeak->enabled ? "Enabled" : "Disabled",
			targetWeak->selected ? "highlighted" : "normal"));
		SetStatus(std::format("Link: highlighted = {}", targetWeak->selected));
	}, 20);
}

void SceneUI::InitButtonWithIcon(xx::Node& page) {
	using namespace scene_ui;
	auto sizes = Card(page, 0, "Icon dimensions", "32, 56 and 80 px with the same border.");
	constexpr std::array<float, 3> sides{ 32, 56, 80 };
	for (int32_t i = 0; i < 3; ++i) {
		ButtonWithIcon(*sizes, { 38.f + i * 136.f, -96 }, sides[i], 4, gg.tp_base.ui_gear, [this, side = int32_t(sides[i])] {
			SetStatus(std::format("Clicked the {} px gear.", side));
		});
		Text(*sizes, { 32.f + i * 136.f, -194 }, std::format("{} px", int32_t(sides[i])), 16);
	}

	auto borders = Card(page, 1, "Border width", "Identical icons with 0, 6 and 12 px borders.");
	for (int32_t i = 0; i < 3; ++i) {
		ButtonWithIcon(*borders, { 40.f + i * 136.f, -104 }, 56, i * 6.f, gg.tp_base.ui_heart, [this, i] {
			SetStatus(std::format("Clicked the heart with a {} px border.", i * 6));
		});
		Text(*borders, { 32.f + i * 136.f, -188 }, std::format("{} px", i * 6), 16);
	}

	auto states = Card(page, 2, "Appearance states", "Hover, persistent highlight and disabled.");
	constexpr std::array<char const*, 3> captions{ "Normal", "Selected", "Disabled" };
	for (int32_t i = 0; i < 3; ++i) {
		auto button = ButtonWithIcon(*states, { 44.f + i * 140.f, -100 }, 60, 5, gg.tp_base.ui_gear, [this, i] {
			SetStatus(std::format("Clicked the {} gear.", i ? "selected" : "normal"));
		});
		State(*button, i != 2, i == 1);
		Text(*states, { 28.f + i * 140.f, -184 }, captions[i], 16);
	}

	auto interactive = Card(page, 3, "Interactive icon", "Click the icon to toggle persistent selection.");
	auto sample = ButtonWithIcon(*interactive, { 44, -104 }, 72, 6, gg.tp_base.ui_heart, {});
	auto weak = xx::WeakFromThis(sample.pointer);
	sample->onClicked = [this, weak] {
		State(*weak, true, !weak->selected);
		SetStatus(weak->selected ? "Selected the icon." : "Cleared the icon selection.");
	};
	Action(*interactive, { 190, -94 }, "Enable / disable", [this, weak] {
		State(*weak, !weak->enabled, weak->selected);
		SetStatus(weak->enabled ? "Enabled the icon." : "Disabled the icon.");
	});
	Action(*interactive, { 190, -158 }, "Swap icon", [this, weak, gear = false]() mutable {
		gear = !gear;
		SwapIcon(weak->At<xx::Image>(1), gear);
		SetStatus("Swapped the icon and kept the button state.");
	});
}

void SceneUI::InitLabelButtonWithIcon(xx::Node& page) {
	using namespace scene_ui;
	auto automatic = Card(page, 0, "Icon and automatic width", "Independent icons with text-sized buttons.");
	auto heart = LabelButtonWithIcon(*automatic, { 20, -92 }, "Favorite", gg.tp_base.ui_heart);
	heart->onClicked = [this] { SetStatus("Clicked Favorite."); };
	auto gear = LabelButtonWithIcon(*automatic, { 244, -92 }, "Settings", gg.tp_base.ui_gear);
	gear->onClicked = [this] { SetStatus("Clicked Settings."); };
	Text(*automatic, { 20, -176 }, "28 px icons / 20 px labels / auto width", 16);

	auto fixed = Card(page, 1, "Fixed dimensions", "Set the button and icon sizes independently.");
	auto wide = LabelButtonWithIcon(*fixed, { 20, -88 }, "Wide action", gg.tp_base.ui_gear, { 400, 52 }, 32);
	wide->onClicked = [this] { SetStatus("Clicked the 400 x 52 button with a 32 px icon."); };
	auto compact = LabelButtonWithIcon(*fixed, { 20, -160 }, "Compact", gg.tp_base.ui_heart, { 230, 48 }, 24);
	compact->onClicked = [this] { SetStatus("Clicked the 230 x 48 button with a 24 px icon."); };

	auto states = Card(page, 2, "Appearance states", "Icon, label and background share one state.");
	constexpr std::array<char const*, 3> captions{ "Normal", "Selected", "Disabled" };
	for (int32_t i = 0; i < 3; ++i) {
		auto button = LabelButtonWithIcon(*states, { i == 1 ? 244.f : 20.f, i == 2 ? -158.f : -88.f },
			captions[i], gg.tp_base.ui_heart, { 192, 48 }, 24);
		button->onClicked = [this, i] {
			SetStatus(std::format("Clicked the {} button.", i ? "selected" : "normal"));
		};
		State(*button, i != 2, i == 1);
	}

	auto dynamic = Card(page, 3, "Dynamic content and state", "Click the sample to select it.");
	auto sample = LabelButtonWithIcon(*dynamic, { 20, -88 }, "Save item", gg.tp_base.ui_heart);
	auto weak = xx::WeakFromThis(sample.pointer);
	sample->onClicked = [this, weak] {
		State(*weak, true, !weak->selected);
		SetStatus(weak->selected ? "Selected the button." : "Cleared the button selection.");
	};
	Action(*dynamic, { 20, -158 }, "Change content", [this, weak, alternate = false]() mutable {
		alternate = !alternate;
		SwapIcon(weak->At<xx::Image>(2), alternate);
		weak->SetTextFTR(alternate ? "Settings" : "Save item");
		SetStatus(std::format("Changed the icon and text. The button is now {} px wide.", weak->size.x));
	});
	Action(*dynamic, { 230, -158 }, "Enable / disable", [this, weak] {
		State(*weak, !weak->enabled, weak->selected);
		SetStatus(weak->enabled ? "Enabled the button." : "Disabled the button.");
	});
}
