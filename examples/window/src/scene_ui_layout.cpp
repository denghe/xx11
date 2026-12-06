#include "pch.h"
#include "scene_ui.h"
#include "scene_ui_helpers.h"

namespace {
	void FillView(SceneUI& scene, xx::ScrollView& view, int32_t rows, bool wide, bool fit = false) {
		view.children[0]->Clear();
		xx::XY contentSize{ wide && !fit ? 660.f : view.size.x, fit ? view.size.y : rows * 58.f + 16.f };
		view.InitContentSize(contentSize);
		for (int32_t i = 0; i < (fit ? 2 : rows); ++i) {
			auto y = contentSize.y - 10 - i * 58.f;
			auto button = view.MakeContent<xx::LabelButton>();
			button->SetSkin(scene_ui::CompactSkin());
			button->Init(31, { 12, y }, gg.a7, float(gg.font0->fontSize))
				(std::format("Item {:02} - click or drag", i + 1));
			button->onClicked = [&scene, i] { scene.SetStatus(std::format("ScrollView: item {} clicked without dragging.", i + 1)); };
			view.MakeContent<xx::Image>()->Init(31, { contentSize.x - 54, y - 6 }, gg.a7,
				gg.tp_base.ui_heart, { 28, 28 });
		}
	}
}

void SceneUI::InitScrollView(xx::Node& page) {
	using namespace scene_ui;
	auto verticalCard = Card(page, 0, "Vertical / clipped content", "Drag, use the wheel, or click a row.");
	auto bothCard = Card(page, 1, "Two axes / overflow", "Drag horizontally; bars overlay the viewport.");
	auto barsCard = Card(page, 2, "Scrollbars / appearance", "Configure the two-axis view above.");
	auto motionCard = Card(page, 3, "Motion / content", "Shared motion settings; test fitting content.");
	auto vertical = verticalCard->Make<xx::ScrollView>();
	vertical->Init(30, { 20, -84 }, gg.a7, 1, { 420, 130 }, { 420, 720 });
	vertical->SetVerticalScrollBarEnabled();
	auto both = bothCard->Make<xx::ScrollView>();
	both->Init(30, { 20, -84 }, gg.a7, 1, { 420, 130 }, { 660, 720 });
	both->SetHorizontalScrollBarEnabled().SetVerticalScrollBarEnabled();
	FillView(*this, *vertical, 12, false);
	FillView(*this, *both, 12, true);
	auto vw = xx::WeakFromThis(vertical.pointer);
	auto bw = xx::WeakFromThis(both.pointer);
	for (int32_t axis = 0; axis < 2; ++axis) {
		auto check = barsCard->Make<xx::CheckBox>();
		check->SetSkin(CompactSkin());
		check->Init(20, { 20.f + axis * 218.f, -78 }, gg.a7, { 202, 42 }, true)
			(axis ? "Vertical" : "Horizontal").onValueChanged = [this, bw, axis](int32_t value) {
			if (axis) bw->SetVerticalScrollBarEnabled(value != 0);
			else bw->SetHorizontalScrollBarEnabled(value != 0);
			SetStatus(std::format("ScrollView: {} bar {}.", axis ? "vertical" : "horizontal", value ? "shown" : "hidden"));
		};
	}
	auto thickness = barsCard->Make<xx::Slider>();
	thickness->SetSkin(CompactSkin());
	thickness->valueToString = [](double value) { return std::format("{:.0f}px", value * 40); };
	auto initialThickness = both->skin->scrollView.Get(both->enabled, both->selected || both->focused).scrollBarWidth;
	thickness->Init(20, { 20, -128 }, gg.a7, 42, 104, 226, 90, initialThickness / 40.0)("Bar size");
	thickness->callbackWhenBlockMoving = true;
	thickness->onChanged = [this, bw](double value) {
		auto size = float(std::round(value * 40));
		bw->SetHorizontalScrollBarEnabled(bw->scrollBarEnabled[0], size)
			.SetVerticalScrollBarEnabled(bw->scrollBarEnabled[1], size);
		SetStatus(std::format("ScrollView: horizontal height / vertical width = {:.0f}px.", size));
	};
	auto opacity = barsCard->Make<xx::Slider>();
	opacity->SetSkin(CompactSkin());
	opacity->valueToString = [](double value) { return std::format("{:.0f}%", value * 100); };
	opacity->Init(20, { 20, -178 }, gg.a7, 42, 104, 226, 90,
		both->skin->scrollView.Get(both->enabled, both->selected || both->focused).scrollBarVerticalAlpha)("Opacity");
	opacity->callbackWhenBlockMoving = true;
	opacity->onChanged = [this, bw](double value) {
		bw->SetHorizontalScrollBarAlpha(float(value)).SetVerticalScrollBarAlpha(float(value));
		SetStatus(std::format("ScrollView: scrollbar opacity = {:.0f}%.", value * 100));
	};
	auto inertia = motionCard->Make<xx::CheckBox>();
	inertia->SetSkin(CompactSkin());
	inertia->Init(20, { 20, -78 }, gg.a7, { 190, 42 }, true)("Inertia").onValueChanged = [this, vw, bw](int32_t value) {
		vw->SetInertiaEnabled(value != 0);
		bw->SetInertiaEnabled(value != 0);
		SetStatus(std::format("ScrollView: release inertia {}.", value ? "enabled" : "disabled"));
	};
	Action(*motionCard, { 234, -78 }, "12 / 24 rows", [this, vw, bw, rows = 12]() mutable {
		rows = rows == 12 ? 24 : 12;
		FillView(*this, *vw, rows, false);
		FillView(*this, *bw, rows, true);
		SetStatus(std::format("ScrollView: rebuilt both views with {} rows.", rows));
	});
	auto speed = motionCard->Make<xx::Slider>();
	speed->SetSkin(CompactSkin());
	speed->valueToString = [](double value) { return std::format("{:.1f}x", value * 6); };
	speed->Init(20, { 20, -128 }, gg.a7, 42, 104, 226, 90, 1.0 / 6)("Wheel");
	speed->callbackWhenBlockMoving = true;
	speed->onChanged = [this, vw, bw](double value) {
		vw->SetMouseWheelSpeed(float(value * 6));
		bw->SetMouseWheelSpeed(float(value * 6));
		SetStatus(std::format("ScrollView: wheel speed {:.1f}x (0x stops scrolling).", value * 6));
	};
	Action(*motionCard, { 20, -178 }, "Top", [this, vw, bw] {
		for (auto w : { vw, bw }) w->UpdateContentPosition({ 0, w->basePos.y + w->dragLimit.y });
		SetStatus("ScrollView: both views at the top left.");
	});
	Action(*motionCard, { 104, -178 }, "End", [this, vw, bw] {
		for (auto w : { vw, bw }) w->UpdateContentPosition({ w->dragLimit.x, w->basePos.y });
		SetStatus("ScrollView: both views at their final row.");
	});
	Action(*motionCard, { 194, -178 }, "Fit / overflow", [this, vw, bw] {
		auto contentSize = bw->children[0]->size;
		auto fit = contentSize.x > bw->size.x || contentSize.y > bw->size.y;
		auto rows = int32_t((vw->children[0]->size.y - 16) / 58);
		FillView(*this, *bw, rows, true, fit);
		SetStatus(fit ? "ScrollView: content fits; overlay bars disappear." : "ScrollView: content overflows on both axes.");
	});
}

void SceneUI::InitLayouter(xx::Node& page) {
	using namespace scene_ui;
	auto narrow = Card(page, 0, "Narrow / automatic wrapping", "260px line width / native 16px text.");
	auto wide = Card(page, 1, "Wide / automatic wrapping", "The same text in a 420px line width.");
	constexpr std::string_view paragraph = "Flow layout wraps text at the boundary. Resize the line width to compare how content flows.";
	for (int32_t i = 0; i < 2; ++i) {
		xx::Layouter layout;
		auto card = i ? wide : narrow;
		layout.SetFont(gg.font0).InitBegin(card->Make<xx::Node>(), 20, { 20, -86 }, gg.a7, i ? 420.f : 260.f)
			.LineSpace(8).Text(paragraph, float(gg.font0->fontSize), 26).InitEnd();
	}
	auto align = Card(page, 2, "Alignment / line height", "Left, center and right on separate 36px lines.");
	xx::Layouter alignment;
	alignment.SetFont(gg.font0).InitBegin(align->Make<xx::Node>(), 20, { 20, -86 }, gg.a7, 420)
		.DefaultLineHeight(36).Text("Left aligned", 20, 36, colors[0]).EndLine()
		.HAlign(xx::HAligns::Center).Text("Centered", 20, 36, colors[1]).EndLine()
		.HAlign(xx::HAligns::Right).Text("Right aligned", 20, 36, colors[2]).InitEnd();
	auto mixed = Card(page, 3, "Mixed content / inline interaction", "Text, images and a button share the same flow.");
	xx::Layouter layout;
	layout.SetFont(gg.font0).InitBegin(mixed->Make<xx::Node>(), 20, { 20, -86 }, gg.a7, 420)
		.DefaultLineHeight(44).Image(gg.tp_base.ui_heart, { 32, 32 })
		.Text("  Icons and labels", 20).EndLine().LineSpace(10);
	auto button = layout.target->Make<xx::LabelButton>();
	button->SetSkin(CompactSkin());
	button->Init(21, 0, gg.a7, 18)("Inline action").onClicked = [this] {
		SetStatus("Layouter: an inline button receives input at its arranged position.");
	};
	layout.Append(*button);
	layout.Text("  + text", 20).EndLine().LineSpace(8)
		.Text(std::u32string_view{ U"UTF-32: \u4e2d\u6587\u4e0e\u56fe\u7247\u6df7\u6392" }, 18, 0, colors[2]).InitEnd();
}

void SceneUI::InitBackground(xx::Node& page) {
	using namespace scene_ui;
	auto outside = Card(page, 0, "Dismiss / outside click", "A dimmed overlay with outside dismissal.");
	Action(*outside, { 20, -92 }, "Open dismissible dialog", [this] { OpenModal(); });
	Text(*outside, { 20, -162 }, "Click inside: stays open. Outside / Esc: closes.", 17);
	auto blocking = Card(page, 1, "Block / explicit close", "Outside clicks and Esc are swallowed.");
	Action(*blocking, { 20, -92 }, "Open blocking dialog", [this] { OpenModal(false); });
	Text(*blocking, { 20, -162 }, "Use the dialog's Close button to dismiss.", 17);
	auto clear = Card(page, 2, "Transparent / input blocker", "The input layer works without a visible shade.");
	Action(*clear, { 20, -92 }, "Open without dimming", [this] { OpenModal(true, false); });
	Text(*clear, { 20, -162 }, "Controls under the overlay remain blocked.", 17);
	auto restore = Card(page, 3, "Restore / previous state", "Closing restores each control's enabled state.");
	auto disabled = Action(*restore, { 20, -92 }, "Disabled sample", [this] { SetStatus("Unexpected disabled input."); });
	State(*disabled, false);
	Action(*restore, { 240, -92 }, "Open dialog", [this] { OpenModal(); });
	Text(*restore, { 20, -162 }, "Disabled sample stays disabled after closing.", 17);
}
