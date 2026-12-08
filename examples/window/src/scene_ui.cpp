#include "pch.h"
#include "scene_ui.h"
#include "scene_ui_helpers.h"
#include "scene_menu.h"

namespace {
	constexpr std::array<char const*, SceneUI::pageCount> names{
		"Button", "LabelButton", "Link", "ImageButton", "ImageLabelButton", "CheckBox",
		"DropDownList", "DropDownList2", "Slider", "TextInput", "Label", "Image", "Scale9", "ScrollView", "LogView", "Layouter", "Background"
	};
	constexpr std::array<char const*, SceneUI::pageCount> descriptions{
		"Basic buttons: dimensions, selection, disabled input and overlapping layers.",
		"Text buttons: automatic sizing, fixed bounds, text updates and interaction states.",
		"Text links: normal, highlighted and disabled states, hover feedback and click actions.",
		"Icon buttons: image dimensions, borders, aspect ratio and interaction states.",
		"Icon and text: spacing, content updates, fixed bounds and interaction states.",
		"Checkboxes: checked, unchecked, selected, disabled and linked values.",
		"Dropdown lists: sizes, initial selections, popup items and programmatic changes.",
		"Scrollable dropdowns: automatic popup direction, height limits and selection.",
		"Sliders: live and release callbacks, value formats, boundaries and disabled input.",
		"Text fields: Unicode, selection, clipboard shortcuts, length limits and submission.",
		"Labels: font sizes, fonts, colors, Unicode and dynamic text.",
		"Images: aspect ratio, stretching, rotation, color, opacity and disabled appearance.",
		"Nine-slice panels: dimensions, texture scale, color and appearance changes.",
		"Scroll views: vertical and horizontal content, bars, wheel speed and inertia.",
		"Logs: append mixed content, browse history and retain up to 100,000 entries.",
		"Flow layout: wrapping width, alignment, line spacing and mixed content.",
		"Modal backgrounds: outside clicks, input blocking, dimming and dismissal."
	};
	void SaveState(xx::Node& node, std::vector<SceneUI::NodeState>& states) {
		states.push_back({ xx::WeakFromThis(&node), node.visible, node.enabled });
		for (auto const& child : node.children) SaveState(*child, states);
	}
	void RestoreState(std::vector<SceneUI::NodeState>& states) {
		for (auto const& state : states) {
			if (auto node = state.node.TryGetPointer()) {
				node->visible = state.visible;
				node->enabled = state.enabled;
			}
		}
		for (auto const& state : states) {
			if (auto node = state.node.TryGetPointer()) {
				node->FillTransRecursive();
			}
		}
		states.clear();
	}
	void ReleaseFocus() {
		gg.SetUIKeyboardHandler({});
		if (auto handler = gg.uiHandler.TryGetPointer(); handler && handler->IsBaseOf<xx::InteractionNode>()) {
			static_cast<xx::InteractionNode*>(handler)->LostFocus();
		}
		gg.uiHandler.Reset();
	}
}

void SceneUI::Init() {
	using namespace scene_ui;
	ui.Emplace()->InitRoot(GalleryScale());
	ui->Make<xx::Image>()->Init(-10, { -640, 400 }, gg.a7, gg.tp_base.ui_dot, { 1280, 800 }, false,
		xx::ImageRadians::Zero, { 15, 22, 33, 255 });
	ui->Make<xx::Image>()->Init(-5, { -624, 384 }, gg.a7, gg.tp_base.ui_dot, { 248, 768 }, false,
		xx::ImageRadians::Zero, { 21, 30, 43, 255 });
	Text(*ui, { -604, 360 }, "UI Gallery", 28, accent);
	Text(*ui, { -604, 316 }, "One component per page", 16);
	pageTitle = Text(*ui, { -344, 358 }, "", 30, xx::RGBA8_White);
	pageDescription = Text(*ui, { -344, 308 }, "", 16);
	pageNumber = Text(*ui, { 608, 354 }, "", 18, accent);
	pageNumber->anchor = gg.a9;

	auto navSkin = CompactSkin();
	navSkin->labelButton.normal.paddings = navSkin->labelButton.highlight.paddings
		= navSkin->labelButton.dark.paddings = { 8, 14, 8, 14 };
	for (int32_t i = 0; i < pageCount; ++i) {
		auto tab = ui->Make<xx::LabelButton>();
		tabs[i] = tab;
		tab->SetSkin(navSkin);
		tab->Init(100, { -608, 280.f - i * 30.f }, gg.a7, 0, { 216, 30 })
			.SetTextFTR(std::format("{:02}  {}", i + 1, names[i])).onClicked = [this, i] { SetPage(i); };
		pages[i] = ui->Make<xx::Node>();
		pages[i]->Init();
	}
	Text(*ui, { -604, -262 }, std::format("{} component pages", pageCount), 16);
	Action(*ui, { -604, -294 }, "< Prev", [this] { SetPage((activePage + pageCount - 1) % pageCount); });
	Action(*ui, { -490, -294 }, "Next >", [this] { SetPage((activePage + 1) % pageCount); });
	Action(*ui, { -604, -352 }, "Back to menu", [] { gg.SwitchScene<SceneMenu>(); });
	Text(*ui, { -344, -288 }, "LAST EVENT", 16, accent);
	status = Text(*ui, { -344, -318 }, "Ready", 17, xx::RGBA8_White);
	Text(*ui, { -344, -367 }, "Hover / click / drag to explore.  Esc: close popup, then return to menu.", 16);

	using Builder = void (SceneUI::*)(xx::Node&);
	constexpr std::array<Builder, pageCount> builders{
		&SceneUI::InitButton, &SceneUI::InitLabelButton, &SceneUI::InitLink, &SceneUI::InitImageButton, &SceneUI::InitImageLabelButton,
		&SceneUI::InitCheckBox, &SceneUI::InitDropDownList, &SceneUI::InitDropDownList2, &SceneUI::InitSlider, &SceneUI::InitTextInput, &SceneUI::InitLabel,
		&SceneUI::InitImage, &SceneUI::InitScale9, &SceneUI::InitScrollView, &SceneUI::InitLogView, &SceneUI::InitLayouter, &SceneUI::InitBackground
	};
	for (int32_t i = 0; i < pageCount; ++i) {
		(this->*builders[i])(*pages[i]);
		SaveState(*pages[i], pageStates[i]);
		pages[i]->SetVisibleRecursive(false);
		pages[i]->SetEnabledRecursive(false);
	}
	SetPage(0);
}

void SceneUI::SetPage(int32_t index) {
	if (index < 0 || index >= pageCount || index == activePage || modal) return;
	// Close an active popup before taking the page snapshot.
	while (auto handler = ui->FindTopESCHandler()) handler->HandleESC();
	ReleaseFocus();
	if (activePage >= 0) {
		SaveState(*pages[activePage], pageStates[activePage]);
		pages[activePage]->SetVisibleRecursive(false);
		pages[activePage]->SetEnabledRecursive(false);
		pages[activePage]->FillTransRecursive();
	}
	activePage = index;
	RestoreState(pageStates[index]);
	for (int32_t i = 0; i < pageCount; ++i) {
		tabs[i]->selected = i == index;
		tabs[i]->FillTransRecursive();
	}
	pageTitle->SetText(names[index]);
	pageDescription->SetText(descriptions[index]);
	pageNumber->SetText(std::format("{:02} / {:02}", index + 1, pageCount));
	SetStatus(std::format("{}: ready. Explore the configurations and states below.", names[index]));
}

void SceneUI::SetStatus(std::string_view text) {
	status->SetText(text);
	std::println("UI: {}", text);
}

void SceneUI::OpenModal(bool dismissOutside, bool dim) {
	if (modal) return;
	ReleaseFocus();
	SaveState(*pages[activePage], modalStates);
	// ScrollView reads wheel state during Update, independently of event swallowing.
	pages[activePage]->SetEnabledRecursive(false);
	pages[activePage]->FillTransRecursive();
	auto layer = ui->Make<xx::Node>();
	layer->Init();
	modal = layer;
	modalShade = layer->Make<xx::Image>();
	modalShade->Init(4000, 0, gg.a5, gg.tp_base.ui_dot, gg.windowSize / scene_ui::GalleryScale(), false,
		xx::ImageRadians::Zero, { 0, 0, 0, uint8_t(dim ? 180 : 0) });
	auto panel = layer->Make<xx::Scale9>();
	xx::UVRect panelCenter;
	panelCenter = gg.tp_base._scale9_ui_panel;
	panel->Init(4002, 0, gg.a5, { 620, 310 },
		gg.tp_base.ui_panel, panelCenter, { 3, 3 }, xx::RGBA8_White);
	layer->Make<xx::Background>()->Init(4001, panel).onOutsideClicked = [this, dismissOutside] {
		if (dismissOutside) {
			CloseModal();
			SetStatus("Background: dismissed by outside click / Esc.");
		}
		else SetStatus("Background: outside input blocked. Use Close dialog to dismiss.");
	};
	panel->Make<xx::Label>()->Init(4003, { 310, 258 }, gg.a5, 28, scene_ui::accent).SetText("Background / modal");
	panel->Make<xx::Label>()->Init(4003, { 310, 201 }, gg.a5, 19).SetText("Inside clicks keep this dialog open.");
	panel->Make<xx::Label>()->Init(4003, { 310, 158 }, gg.a5, 17)
		.SetText(dismissOutside ? "Outside click or Esc closes the dialog." : "Outside clicks and Esc are blocked in this configuration.");
	auto close = panel->Make<xx::LabelButton>();
	close->SetSkin(scene_ui::CompactSkin());
	close->Init(4003, { 310, 78 }, gg.a5, 20).SetTextFTR("Close dialog").onClicked = [this] {
		CloseModal();
		SetStatus("Background: dialog closed; previous control states restored.");
	};
	SetStatus("Background: modal open; underlying controls are blocked.");
}

void SceneUI::CloseModal() {
	if (!modal) return;
	ReleaseFocus();
	if (auto handler = modal->FindTopESCHandler()) handler->escHandler = false;
	modal->SetVisibleRecursive(false);
	modal->SetEnabledRecursive(false);
	// The Background may be dispatching this callback; destroy it after dispatch.
	gg.delayUpdates.Emplace([w = modal] { if (w) w->SwapRemove(); });
	modal.Reset();
	modalShade.Reset();
	RestoreState(modalStates);
}

bool SceneUI::HandleESC() {
	if (auto handler = ui->FindTopESCHandler()) {
		handler->HandleESC();
		return true;
	}
	return false;
}

void SceneUI::Draw() { gg.DrawNode(ui); }

void SceneUI::OnResize(bool modeChanged_) {
	if (!ui) return;
	ui->Resize(scene_ui::GalleryScale());
	if (modalShade) {
		auto color = modalShade->color;
		modalShade->Init(4000, 0, gg.a5, gg.tp_base.ui_dot, gg.windowSize / scene_ui::GalleryScale(), false,
			xx::ImageRadians::Zero, color);
	}
}
