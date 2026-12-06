#include "pch.h"
#include "game.h"
#include "scene_ui.h"
#include "scene_menu.h"

namespace {
	constexpr xx::RGBA8 accent{ 130, 220, 255, 255 };
	constexpr std::array<xx::RGBA8, 3> sampleColors{
		xx::RGBA8{ 130, 220, 255, 255 },
		xx::RGBA8{ 255, 190, 130, 255 },
		xx::RGBA8{ 170, 255, 170, 255 }
	};
}

void SceneUI::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(100, { -608, 374 }, gg.a7, 32)("xx_ui_* interactive tests");
	ui->Make<xx::LabelButton>()->Init(100, { 608, 374 }, gg.a9, 20)("Back to menu").onClicked = [] {
		gg.SwitchScene<SceneMenu>();
	};
	constexpr std::array<char const*, 3> names{ "Controls", "Images / text", "Scroll / layout" };
	for (int32_t i = 0; i < int32_t(pages.size()); ++i) {
		auto tab = ui->Make<xx::LabelButton>();
		tabs[i] = tab;
		tab->Init(100, { -608.f + i * 300.f, 306 }, gg.a7, 20)(names[i]).onClicked = [this, i] {
			SetPage(i);
		};
		auto page = ui->Make<xx::Node>();
		page->Init();
		pages[i] = page;
	}
	ui->Make<xx::Scale9>()->Init(0, { -612, 238 }, gg.a7, { 1224, 540 });
	status = ui->Make<xx::Label>();
	status->Init(100, { -608, -326 }, gg.a7, 20, accent)("Ready");
	ui->Make<xx::Label>()->Init(100, { -608, -370 }, gg.a7, 17)(
		"Hover / click / drag controls. Resize the window. Esc: close popup, then return to menu.");
	InitControls(*pages[0]);
	InitImages(*pages[1]);
	InitLayout(*pages[2]);
	SetPage(0);
}

void SceneUI::InitControls(xx::Node& page) {
	page.Make<xx::Label>()->Init(10, { -585, 216 }, gg.a7, 23, accent)("Buttons / hover / states");
	sampleButton = page.Make<xx::Button>();
	sampleButton->Init(20, { -585, 160 }, gg.a7, { 150, 64 });
	sampleButton->Make<xx::Label>()->Init(21, { 75, 32 }, gg.a5, 20)("Button");
	sampleButton->onClicked = [this] {
		SetStatus(std::format("Button clicked: {}", ++clicks));
	};
	auto labelButton = page.Make<xx::LabelButton>();
	labelButton->Init(20, { -415, 160 }, gg.a7, 20)("LabelButton");
	labelButton->onClicked = [this, w = xx::WeakFromThis(labelButton.pointer)] {
		w->operator()(std::format("Clicks: {}", ++clicks));
		SetStatus("LabelButton: text and automatic button size updated");
	};
	page.Make<xx::ImageButton>()->Init(20, { -205, 160 }, gg.a7, 5, gg.tp_base.ui_gear, { 64, 64 }).onClicked = [this] {
		SetStatus(std::format("ImageButton clicked: {}", ++clicks));
	};
	page.Make<xx::ImageLabelButton>()->Init(20, { -585, 70 }, gg.a7, 20)
		(gg.tp_base.ui_heart, { 32, 32 }, { 30, 30 })("Icon + label").onClicked = [this] {
		SetStatus(std::format("ImageLabelButton clicked: {}", ++clicks));
	};
	enabledButton = page.Make<xx::LabelButton>();
	enabledButton->Init(20, { -325, 70 }, gg.a7, 20)("Enabled").onClicked = [this] {
		SetStatus("Enabled button: uncheck Enabled to test disabled input and dimming");
	};
	page.Make<xx::CheckBox>()->Init(20, { -585, -20 }, gg.a7, { 250, 66 }, true)("Enabled").onValueChanged = [this](int32_t value) {
		enabledButton->SetEnabledRecursive(value != 0);
		SetStatus(std::format("CheckBox: enabled = {}", value != 0));
	};
	page.Make<xx::CheckBox>()->Init(20, { -315, -20 }, gg.a7, { 250, 66 }, false)("Selected").onValueChanged = [this](int32_t value) {
		sampleButton->selected = value != 0;
		sampleButton->skin->SkinUpdate(sampleButton.GetPointer());
		SetStatus(std::format("CheckBox / SkinUpdate: selected = {}", value != 0));
	};
	page.Make<xx::Label>()->Init(10, { -585, -112 }, gg.a7, 18)("Overlap test: only the higher z button should react.");
	page.Make<xx::LabelButton>()->Init(20, { -585, -170 }, gg.a7, 20)("Lower z").onClicked = [this] {
		SetStatus("Overlap: lower z button clicked in its uncovered area");
	};
	page.Make<xx::LabelButton>()->Init(30, { -510, -198 }, gg.a7, 20)("Higher z").onClicked = [this] {
		SetStatus("Overlap: higher z button wins");
	};
	page.Make<xx::LabelButton>()->Init(20, { -290, -198 }, gg.a7, 20)("Open modal").onClicked = [this] {
		OpenModal();
	};

	page.Make<xx::Label>()->Init(10, { 35, 216 }, gg.a7, 23, accent)("DropDownList / Slider");
	dropdown = page.Make<xx::DropDownList>();
	dropdown->InitBegin(40, { 35, 160 }, gg.a7, { 260, 66 });
	for (auto text : { U"Red", U"Green", U"Blue" }) dropdown->items.Emplace(text);
	dropdown->InitEnd();
	dropdown->onSelectedIndexChanged = [this](int32_t index) {
		SetStatus(std::format("DropDownList: selected index = {}", index));
	};
	dropdown->onAfterPop = [this] {
		dropdown->ItemsAt(dropdown->selectedIndex)->SetHighLight(true);
		SetStatus("DropDownList: opened; choose an item, click outside, or press Esc");
	};
	dropdown->onPopClosed = [this] {
		SetStatus("DropDownList: popup closed");
	};
	page.Make<xx::LabelButton>()->Init(20, { 320, 160 }, gg.a7, 20)("Next item").onClicked = [this] {
		auto index = (dropdown->selectedIndex + 1) % dropdown->items.len;
		dropdown->SetSelectedIndex(index);
		SetStatus(std::format("DropDownList::SetSelectedIndex({})", index));
	};
	liveSlider = page.Make<xx::Slider>();
	liveSlider->valueToString = [](double value) { return std::format("{:.0f}%", value * 100); };
	liveSlider->Init(20, { 35, 58 }, gg.a7, 66, 130, 260, 130, 0.25)("Live");
	liveSlider->callbackWhenBlockMoving = true;
	liveSlider->onChanged = [this](double value) {
		SetStatus(std::format("Slider live callback: {:.1f}%", value * 100));
	};
	commitSlider = page.Make<xx::Slider>();
	commitSlider->valueToString = liveSlider->valueToString;
	commitSlider->Init(20, { 35, -30 }, gg.a7, 66, 130, 260, 130, 0.75)("Commit");
	commitSlider->onChanged = [this](double value) {
		SetStatus(std::format("Slider release callback: {:.1f}%", value * 100));
	};
	for (int32_t i = 0; i < 3; ++i) {
		page.Make<xx::LabelButton>()->Init(20, { 35.f + i * 165.f, -127 }, gg.a7, 18)
			(std::format("{}%", i * 50)).onClicked = [this, i] {
			liveSlider->SetValueEx(i * 0.5);
			commitSlider->SetValueEx(i * 0.5);
			SetStatus(std::format("Slider::SetValueEx: both values = {}%", i * 50));
		};
	}
	page.Make<xx::CheckBox>()->Init(20, { 35, -211 }, gg.a7, { 340, 66 }, true)("Live on drag").onValueChanged = [this](int32_t value) {
		liveSlider->callbackWhenBlockMoving = value != 0;
		SetStatus(std::format("Slider: callbackWhenBlockMoving = {}", value != 0));
	};
}

void SceneUI::InitImages(xx::Node& page) {
	page.Make<xx::Label>()->Init(10, { -585, 216 }, gg.a7, 23, accent)("Label / font / dynamic text");
	dynamicLabel = page.Make<xx::Label>();
	dynamicLabel->Init(10, { -585, 160 }, gg.a7, 26, accent)(std::u32string_view{ U"Label: UTF-32 / \u4e2d\u6587" });
	page.Make<xx::Label>()->Init(10, { -585, 105 }, gg.a7, 20)(std::u8string_view{ u8"font0 / UTF-8 (ASCII)" });
	page.Make<xx::Label>()->Init(10, { -585, 65 }, gg.a7, 20).SetFont(gg.font2)("font2 / SetFont");
	page.Make<xx::LabelButton>()->Init(20, { -585, 10 }, gg.a7, 18)("Text / color / font").onClicked = [this] {
		++textStep;
		dynamicLabel->SetFont(textStep % 2 ? gg.font2 : gg.font0)
			.SetColor(sampleColors[textStep % sampleColors.size()])
			.SetText(std::format("Label::SetText #{}", textStep));
		SetStatus("Label: changed text, font and color");
	};
	page.Make<xx::LabelButton>()->Init(20, { -290, 10 }, gg.a7, 18)("Clear").onClicked = [this] {
		dynamicLabel->Clear();
		SetStatus("Label::Clear; use Text / color / font to restore it");
	};
	page.Make<xx::Label>()->Init(10, { -585, -80 }, gg.a7, 21, accent)("Image: aspect / stretch / rotation / tint");
	page.Make<xx::Image>()->Init(10, { -570, -208 }, gg.a4, gg.tp_base.ui_heart, { 64, 64 });
	page.Make<xx::Image>()->Init(10, { -460, -208 }, gg.a4, gg.tp_base.ui_heart, { 112, 48 }, false);
	page.Make<xx::Image>()->Init(10, { -230, -240 }, gg.a1, gg.tp_base.ui_heart, { 64, 64 }, true, xx::ImageRadians::PiDiv2);
	page.Make<xx::Image>()->Init(10, { -155, -208 }, gg.a4, gg.tp_base.ui_heart, { 64, 64 }, true, xx::ImageRadians::Zero, sampleColors[1]);
	constexpr std::array<char const*, 4> imageNames{ "Aspect", "Stretch", "Rotate 90", "Tint" };
	constexpr std::array<float, 4> imageXs{ -570, -460, -300, -155 };
	for (size_t i = 0; i < imageNames.size(); ++i) {
		page.Make<xx::Label>()->Init(10, { imageXs[i], -256 }, gg.a7, 16)(imageNames[i]);
	}

	page.Make<xx::Label>()->Init(10, { 35, 216 }, gg.a7, 23, accent)("Scale9 / appearance / Skin");
	auto const& frame = gg.tp_base.ui_s9;
	xx::UVRect center;
	center = gg.tp_base._scale9_ui_s9;
	page.Make<xx::Scale9>()->Init(10, { 35, 160 }, gg.a7, { 120, 70 }, frame, center);
	page.Make<xx::Scale9>()->Init(10, { 180, 160 }, gg.a7, { 380, 70 }, frame, center);
	page.Make<xx::Scale9>()->Init(10, { 35, 60 }, gg.a7, { 120, 190 }, frame, center);
	scale9Sample = page.Make<xx::Scale9>();
	scale9Sample->Init(10, { 180, 60 }, gg.a7, { 380, 190 }, frame, center, { 3, 3 }, sampleColors[0]);
	page.Make<xx::LabelButton>()->Init(20, { 180, -160 }, gg.a7, 20)("SetAppearance").onClicked = [this] {
		++configIndex;
		auto const& panel = scale9Sample->skin->scale9.background;
		auto const& frame = configIndex % 2 ? panel.frame : gg.tp_base.ui_s9;
		xx::UVRect center;
		center = gg.tp_base._scale9_ui_s9;
		if (configIndex % 2) center = panel.center;
		scale9Sample->SetAppearance(frame, center, xx::XY{ float(configIndex % 3 + 1) },
			sampleColors[configIndex % sampleColors.size()]);
		SetStatus(std::format("Scale9::SetAppearance: local tint and texture scale x{}", configIndex % 3 + 1));
	};
	page.Make<xx::Label>()->Init(10, { 35, -264 }, gg.a7, 17)("Independent config; other controls keep their skin.");
}

void SceneUI::InitLayout(xx::Node& page) {
	page.Make<xx::Label>()->Init(10, { -585, 216 }, gg.a7, 21, accent)("ScrollView: drag / release / inertia");
	page.Make<xx::Scale9>()->Init(10, { -589, 169 }, gg.a7, { 548, 218 });
	scroll = page.Make<xx::ScrollView>();
	scroll->Init(20, { -585, 165 }, gg.a7, 1, { 540, 210 }, { 700, 900 });
	scroll->SetHorizontalScrollBarEnabled().SetVerticalScrollBarEnabled();
	scroll->SetMouseWheelSpeed(1.f);
	FillScroll();
	page.Make<xx::LabelButton>()->Init(20, { -585, -61 }, gg.a7, 18)("Top").onClicked = [this] {
		scroll->UpdateContentPosition({ 0, scroll->basePos.y + scroll->dragLimit.y });
		SetStatus("ScrollView: top left");
	};
	page.Make<xx::LabelButton>()->Init(20, { -455, -61 }, gg.a7, 18)("Bottom").onClicked = [this] {
		scroll->UpdateContentPosition({ scroll->dragLimit.x, scroll->basePos.y });
		SetStatus("ScrollView: bottom right");
	};
	page.Make<xx::LabelButton>()->Init(20, { -300, -61 }, gg.a7, 18)("12 / 24 rows").onClicked = [this] {
		scrollItemCount = scrollItemCount == 12 ? 24 : 12;
		FillScroll();
		SetStatus(std::format("ScrollView::InitContentSize: {} rows; position reset", scrollItemCount));
	};
	auto setScrollBar = [this](int32_t axis, bool enabled, float thickness) {
		if (axis == 0) scroll->SetHorizontalScrollBarEnabled(enabled, thickness);
		else scroll->SetVerticalScrollBarEnabled(enabled, thickness);
		thickness = axis == 0 ? scroll->scrollBarHeight : scroll->scrollBarWidth;
		auto& cfg = scroll->skin->scrollView.scrollbar;
		thickness = std::max(0.f, thickness < 0.f ? (axis == 0 ? cfg.height : cfg.width) : thickness);
		SetStatus(std::format("{} scrollbar: {}, {} = {:.0f} px",
			axis == 0 ? "Horizontal" : "Vertical", enabled ? "on" : "off",
			axis == 0 ? "height" : "width", thickness));
	};
	auto sizeFromValue = [](double value) { return float(std::round(value * 40.0)); };
	for (int32_t axis = 0; axis < 2; ++axis) {
		auto x = -585.f + axis * 280.f;
		page.Make<xx::CheckBox>()->Init(20, { x, -121 }, gg.a7, { 260, 58 }, scroll->scrollBarEnabled[axis])
			(axis == 0 ? "Horizontal" : "Vertical").onValueChanged = [setScrollBar, axis](int32_t value) {
			setScrollBar(axis, value != 0, -1.f);
		};
		auto slider = page.Make<xx::Slider>();
		slider->valueToString = [sizeFromValue](double value) { return std::format("{:.0f} px", sizeFromValue(value)); };
		auto thickness = axis == 0 ? scroll->scrollBarHeight : scroll->scrollBarWidth;
		auto& cfg = scroll->skin->scrollView.scrollbar;
		thickness = std::max(0.f, thickness < 0.f ? (axis == 0 ? cfg.height : cfg.width) : thickness);
		slider->Init(20, { x, -181 }, gg.a7, 58, 110, 60, 90, thickness / 40.0)(axis == 0 ? "Height" : "Width");
		slider->callbackWhenBlockMoving = true;
		slider->onChanged = [this, setScrollBar, sizeFromValue, axis](double value) {
			setScrollBar(axis, scroll->scrollBarEnabled[axis], sizeFromValue(value));
		};
		auto opacity = page.Make<xx::Slider>();
		opacity->valueToString = [](double value) { return std::format("{:.0f}%", value * 100.0); };
		auto alpha = std::clamp(scroll->scrollBarAlpha[axis] < 0.f
			? cfg.alpha[axis] : scroll->scrollBarAlpha[axis], 0.f, 1.f);
		opacity->Init(20, { x, -241 }, gg.a7, 58, 110, 60, 90, alpha)("Opacity");
		opacity->callbackWhenBlockMoving = true;
		opacity->onChanged = [this, axis](double value) {
			if (axis == 0) scroll->SetHorizontalScrollBarAlpha(float(value));
			else scroll->SetVerticalScrollBarAlpha(float(value));
			auto alpha = scroll->scrollBarAlpha[axis];
			SetStatus(std::format("{} scrollbar opacity: {:.0f}%",
				axis == 0 ? "Horizontal" : "Vertical", alpha * 100.f));
		};
	}

	page.Make<xx::Label>()->Init(10, { 35, 216 }, gg.a7, 21, accent)("Layouter: wrap / image / text / button");
	xx::Layouter layout;
	layout.InitBegin(page.Make<xx::Node>(), 20, { 35, 165 }, gg.a7, 530)
		.Text("Text wraps automatically at the panel boundary. ", 22)
		.Image(gg.tp_base.ui_gear, { 36, 36 })
		.Text(" Icons share a line with labels.", 22)
		.EndLine().LineSpace(12)
		.HAlign(xx::HAligns::Center).Text("Centered line", 22, 32, accent).EndLine()
		.HAlign(xx::HAligns::Right).Text("Right aligned line", 20, 32, sampleColors[1]).EndLine()
		.LineSpace(12).HAlign().DefaultLineHeight(64).LeftMargin(8);
	auto inlineButton = layout.target->Make<xx::LabelButton>();
	inlineButton->Init(21, 0, gg.a7, 18)("Inline button").onClicked = [this] {
		SetStatus("Layouter::Append: inline button clicked");
	};
	layout.Append(*inlineButton);
	layout.Image(gg.tp_base.ui_heart, { 44, 44 }).Text(" + mixed content", 18).EndLine()
		.LeftMargin(0).DefaultLineHeight(0).LineSpace(12)
		.Text(std::u8string_view{ u8"UTF-8 (ASCII) / UTF-32: " }, 20)
		.Text(std::u32string_view{ U"\u4e2d\u6587\u4e0e\u56fe\u7247\u6df7\u6392\u3002" }, 20, 0, sampleColors[2])
		.InitEnd();
	auto speedFromValue = [](double value) { return float(std::round(value * 60.0) / 10.0); };
	auto wheelSpeed = page.Make<xx::Slider>();
	wheelSpeed->valueToString = [speedFromValue](double value) { return std::format("{:.1f}x", speedFromValue(value)); };
	wheelSpeed->Init(20, { 35, -125 }, gg.a7, 60, 200, 230, 100, scroll->mouseWheelY / xx::ScrollView::cMouseWheelBaseSpeed / 6.0)("Wheel speed");
	wheelSpeed->callbackWhenBlockMoving = true;
	wheelSpeed->onChanged = [this, speedFromValue](double value) {
		scroll->SetMouseWheelSpeed(speedFromValue(value));
		SetStatus(std::format("Wheel speed: {:.1f}x (1x = baseline; 0x = stopped)", scroll->mouseWheelY / xx::ScrollView::cMouseWheelBaseSpeed));
	};
	page.Make<xx::LabelButton>()->Init(20, { 35, -211 }, gg.a7, 18)("Open modal").onClicked = [this] {
		OpenModal();
	};
	page.Make<xx::Label>()->Init(10, { 260, -229 }, gg.a7, 16)("Background blocks outside input.");
}

void SceneUI::FillScroll() {
	scroll->children[0]->Clear();
	XY contentSize{ 700, scrollItemCount * 76.f + 24 };
	scroll->InitContentSize(contentSize);
	for (int32_t i = 0; i < scrollItemCount; ++i) {
		float y = contentSize.y - 12 - i * 76.f;
		scroll->MakeContent<xx::LabelButton>()->Init(21, { 16, y }, gg.a7, 18)
			(std::format("Item {:02} - click or drag", i + 1)).onClicked = [this, i] {
			SetStatus(std::format("ScrollView item {} clicked (release without dragging)", i + 1));
		};
		scroll->MakeContent<xx::Label>()->Init(21, { 390, y - 20 }, gg.a7, 18)("Clipped edge ->");
		scroll->MakeContent<xx::Image>()->Init(21, { 630, y - 8 }, gg.a7, gg.tp_base.ui_heart, { 40, 40 });
	}
	scroll->UpdateContentPosition({ 0, scroll->basePos.y + scroll->dragLimit.y });
}

void SceneUI::SetPage(int32_t index) {
	if (auto handler = gg.uiHandler.TryGetPointer(); handler && handler->IsBaseOf<xx::InteractionNode>()) {
		static_cast<xx::InteractionNode*>(handler)->LostFocus();
	}
	gg.uiHandler.Reset();
	activePage = index;
	for (int32_t i = 0; i < int32_t(pages.size()); ++i) {
		pages[i]->SetVisibleRecursive(i == index);
		pages[i]->SetEnabledRecursive(i == index);
		tabs[i]->selected = i == index;
		tabs[i]->skin->SkinUpdate(tabs[i].GetPointer());
	}
	// Preserve the checkbox-controlled state when returning to the controls page.
	if (index == 0) {
		auto enabled = pages[0]->FindFirstType<xx::CheckBox>();
		enabledButton->SetEnabledRecursive(enabled->value);
	}
	constexpr std::array<char const*, 3> hints{
		"Controls: hover, click, toggle, select, drag sliders, and test overlapping buttons.",
		"Images / text: change text, clear it, compare images, and cycle the Scale9 config.",
		"Scroll / layout: drag / release; bars 0-40 px; opacity 0-100%; Wheel speed 0-6x (1x = baseline)."
	};
	SetStatus(hints[index]);
}

void SceneUI::SetStatus(std::string_view text) {
	status->SetText(text);
	std::println("UI: {}", text);
}

void SceneUI::OpenModal() {
	if (modal) return;
	// ScrollView polls wheel state directly, so event swallowing alone is insufficient.
	pages[activePage]->SetEnabledRecursive(false);
	auto layer = ui->Make<xx::Node>();
	layer->Init();
	modal = layer;
	modalShade = layer->Make<xx::Image>();
	modalShade->Init(4000, 0, gg.a5, gg.tp_base.ui_dot, gg.windowSize / gg.scale, false,
		xx::ImageRadians::Zero, { 0, 0, 0, 180 });
	auto panel = layer->Make<xx::Scale9>();
	panel->Init(4002, 0, gg.a5, { 620, 300 });
	layer->Make<xx::Background>()->Init(4001, panel).onOutsideClicked = [this] {
		CloseModal();
		SetStatus("Background: outside click / Esc closed the dialog");
	};
	panel->Make<xx::Label>()->Init(4003, { 310, 250 }, gg.a5, 28, accent)("Background / modal");
	panel->Make<xx::Label>()->Init(4003, { 310, 193 }, gg.a5, 20)("Click inside: stays open.");
	panel->Make<xx::Label>()->Init(4003, { 310, 151 }, gg.a5, 18)("Click outside or press Esc: closes.");
	panel->Make<xx::LabelButton>()->Init(4003, { 310, 65 }, gg.a5, 20)("Close dialog").onClicked = [this] {
		CloseModal();
		SetStatus("Background: dialog closed with its button");
	};
	SetStatus("Background: modal open; underlying controls should not react");
}

void SceneUI::CloseModal() {
	if (!modal) return;
	gg.uiHandler.Reset();
	// Remove after input dispatch so a Background callback never destroys itself.
	gg.delayUpdates.Emplace([w = modal] {
		if (w) w->SwapRemove();
	});
	modal.Reset();
	modalShade.Reset();
	pages[activePage]->SetEnabledRecursive(true);
	if (activePage == 0) {
		enabledButton->SetEnabledRecursive(pages[0]->FindFirstType<xx::CheckBox>()->value);
	}
}

bool SceneUI::HandleESC() {
	if (auto handler = ui->FindTopESCHandler()) {
		handler->HandleESC();
		return true;
	}
	return false;
}

void SceneUI::Draw() {
	gg.DrawNode(ui);
}

void SceneUI::OnResize(bool modeChanged_) {
	if (!ui) return;
	ui->Resize(gg.scale);
	if (modalShade) {
		modalShade->Init(4000, 0, gg.a5, gg.tp_base.ui_dot, gg.windowSize / gg.scale, false,
			xx::ImageRadians::Zero, { 0, 0, 0, 180 });
	}
}
