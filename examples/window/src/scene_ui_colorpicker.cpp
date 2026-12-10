#include "pch.h"
#include "scene_ui_colorpicker.h"
#include "scene_ui_helpers.h"
#include <random>

namespace {
	constexpr float cPanelW{ 400.f }, cPanelH{ 620.f }, cPanelTop{ 300.f };
	constexpr float cPanelLefts[SceneColorPicker::cPanelCount]{ -620.f, -200.f, 220.f };
	constexpr float cContentW{ 360.f };
	constexpr float cPickerTop{ -80.f };

	std::string DescribeColor(xx::ColorPicker const& picker) {
		return std::format("{}   rgba({}, {}, {}, {})", picker.GetColorText()
			, picker.color.r, picker.color.g, picker.color.b, picker.color.a);
	}

	std::string DescribeHSV(xx::ColorPicker const& picker) {
		return std::format("h {:.3f}   s {:.3f}   v {:.3f}   a {:.3f}"
			, picker.hue, picker.saturation, picker.value, picker.alphaValue);
	}
}

void ColorSample::Draw() {
	if (!frame.tex) return;
	auto& q = gg.Quad();
	auto cell = std::max(2.f, checkerSize);
	auto cols = (int32_t)std::ceil(size.x / cell), rows = (int32_t)std::ceil(size.y / cell);
	auto draw = [&](XY localPos, XY localSize, xx::RGBA8 c) {
		q.Draw(*frame.tex, frame.uvRect, worldMinXY + localPos * worldScale, 0
			, localSize * worldScale / frame.Size(), 0, 1.f, c);
	};
	for (int32_t row = 0; row < rows; ++row) {
		for (int32_t col = 0; col < cols; ++col) {
			auto cellSize = XY{ std::min(cell, size.x - col * cell), std::min(cell, size.y - row * cell) };
			if (cellSize.x <= 0 || cellSize.y <= 0) continue;
			draw({ col * cell, row * cell }, cellSize, ((row + col) & 1) ? checkerColor1 : checkerColor0);
		}
	}
	// Premultiplied, so the blend state composites it over the checkerboard.
	auto a = (uint8_t)(color.a * alpha);
	draw({}, size, { (uint8_t)(color.r * a / 255), (uint8_t)(color.g * a / 255), (uint8_t)(color.b * a / 255), a });
}

void SceneColorPicker::Init() {
	using namespace scene_ui;
	ui.Emplace()->InitRoot(GalleryScale());
	ui->Make<xx::Image>()->Init(-10, { -640, 400 }, gg.a7, gg.tp_base.ui_dot, { 1280, 800 }, false,
		xx::ImageRadians::Zero, { 15, 22, 33, 255 });
	ui->Make<xx::Label>()->Init(1, { 0, 376 }, gg.a8, 30).SetText("ColorPicker");
	ui->Make<xx::Label>()->Init(1, { 0, 340 }, gg.a8, 16, muted)
		.SetText("Saturation / value square, hue bar, optional alpha bar, preview and hex text.   Esc: back to menu");
	auto statusLabel = ui->Make<xx::Label>();
	statusLabel->Init(1, { -620, -350 }, gg.a7, 17, xx::RGBA8_White);
	statusLabel->SetText("Ready: drag inside a picker, or use the buttons.");
	status = statusLabel;

	auto makePanel = [this](int32_t index, std::string_view title, std::string_view description) {
		auto panel = ui->Make<xx::Node>();
		panel->Init(0, { cPanelLefts[index], cPanelTop });
		panel->Make<xx::Image>()->Init(1, 0, gg.a7, gg.tp_base.ui_dot, { cPanelW, cPanelH }, false,
			xx::ImageRadians::Zero, { 26, 35, 49, 255 });
		panel->Make<xx::Image>()->Init(2, 0, gg.a7, gg.tp_base.ui_dot, { 3, 42 }, false,
			xx::ImageRadians::Zero, accent);
		Text(*panel, { 20, -18 }, title, 21, accent);
		Text(*panel, { 20, -50 }, description, 16);
		return panel;
	};

	// Builds the picker plus its readout labels and color sample.
	auto makePicker = [this](xx::Node& panel, int32_t index, float pickerHeight
		, xx::RGBA8 color, bool alphaEnabled) {
		auto& state = panels[index];
		auto picker = panel.Make<xx::ColorPicker>();
		picker->SetSkin(CompactSkin());
		// Set before Init: the hex label caches the text produced during Init.
		picker->colorToString = [alphaEnabled](xx::RGBA8 c) { return xx::ColorPicker::ToHex(c, alphaEnabled); };
		picker->Init(20, { 20, cPickerTop }, gg.a7, { cContentW, pickerHeight }, color, alphaEnabled);
		state.picker = picker;
		state.hex = Text(panel, { 20, cPickerTop - pickerHeight - 26 }, "", 17, colors[2]);
		state.hsv = Text(panel, { 20, cPickerTop - pickerHeight - 56 }, "", 16);
		auto sample = panel.Make<ColorSample>();
		sample->frame = gg.tp_base.ui_dot;
		sample->Init(5, { 20, cPickerTop - pickerHeight - 90 }, gg.a7, 1, { cContentW, 60 });
		state.sample = sample;
		picker->onChanged = [this, index](xx::RGBA8 c) {
			++events;
			Refresh(index);
			SetStatus(std::format("Panel {} callback #{}: {}", index + 1, events, xx::ColorPicker::ToHex(c, panels[index].picker->alphaEnabled)));
		};
		return picker;
	};

	// Lays buttons out left to right using their measured widths.
	auto buttonRow = [](xx::Node& panel, float y
		, std::initializer_list<std::pair<std::string_view, std::function<void()>>> items) {
		float x = 20;
		for (auto const& item : items) {
			auto button = Action(panel, { x, y }, item.first, item.second);
			x += button->size.x + 10;
		}
	};

	// Panel 1: live callback, alpha bar enabled.
	auto panelA = makePanel(0, "Live callback / alpha", "onChanged fires while dragging.");
	auto pickerA = makePicker(*panelA, 0, 300, xx::RGBA8{ 255, 128, 64, 200 }, true);
	pickerA->callbackWhenDragging = true;
	Text(*panelA, { 20, -556 }, "Drag the square, the hue bar or the alpha bar.", 16);

	// Panel 2: release callback, no alpha bar.
	auto panelB = makePanel(1, "Release callback / no alpha", "onChanged fires when the drag ends.");
	auto pickerB = makePicker(*panelB, 1, 240, xx::RGBA8{ 64, 160, 255, 255 }, false);
	buttonRow(*panelB, -486, {
		{ "Red", [this] { if (auto p = panels[1].picker.TryGetPointer()) p->SetColorEx(xx::RGBA8_Red); } },
		{ "Green", [this] { if (auto p = panels[1].picker.TryGetPointer()) p->SetColorEx(xx::RGBA8_Green); } },
		{ "Blue", [this] { if (auto p = panels[1].picker.TryGetPointer()) p->SetColorEx(xx::RGBA8_Blue); } },
		{ "Black", [this] { if (auto p = panels[1].picker.TryGetPointer()) p->SetColorEx(xx::RGBA8_Black); } },
	});
	buttonRow(*panelB, -540, {
		{ "Copy from panel 1", [this] {
			auto a = panels[0].picker.TryGetPointer();
			if (auto b = panels[1].picker.TryGetPointer(); a && b) {
				b->SetColorEx({ a->color.r, a->color.g, a->color.b, 255 });
			}
		} },
	});

	// Panel 3: disabled look and programmatic changes.
	auto panelC = makePanel(2, "Disabled / programmatic", "Starts disabled; buttons still work.");
	auto pickerC = makePicker(*panelC, 2, 240, xx::RGBA8{ 170, 240, 184, 255 }, true);
	buttonRow(*panelC, -486, {
		{ "White", [this] { if (auto p = panels[2].picker.TryGetPointer()) p->SetColorEx(xx::RGBA8_White); } },
		{ "HSV 0.5/1/1", [this] { if (auto p = panels[2].picker.TryGetPointer()) p->SetHSVEx(0.5, 1, 1); } },
		{ "Alpha 50%", [this] {
			if (auto p = panels[2].picker.TryGetPointer()) p->SetHSVEx(p->hue, p->saturation, p->value, 0.5);
		} },
	});
	buttonRow(*panelC, -540, {
		{ "Random", [this] {
			static std::mt19937 rng{ std::random_device{}() };
			std::uniform_int_distribution<int32_t> dist(0, 255);
			if (auto p = panels[2].picker.TryGetPointer()) {
				p->SetColorEx({ (uint8_t)dist(rng), (uint8_t)dist(rng), (uint8_t)dist(rng), (uint8_t)dist(rng) });
			}
		} },
		{ "Enable / disable", [this] {
			if (auto p = panels[2].picker.TryGetPointer()) {
				p->SetEnabledRecursive(!p->enabled);
				p->FillTransRecursive();
				SetStatus(p->enabled ? "Panel 3 enabled" : "Panel 3 disabled; the value is preserved");
			}
		} },
	});
	scene_ui::State(*pickerC, false);

	for (int32_t i = 0; i < cPanelCount; ++i) Refresh(i);
}

void SceneColorPicker::Refresh(int32_t index) {
	auto& state = panels[index];
	auto picker = state.picker.TryGetPointer();
	if (!picker) return;
	if (auto label = state.hex.TryGetPointer()) label->SetText(DescribeColor(*picker));
	if (auto label = state.hsv.TryGetPointer()) label->SetText(DescribeHSV(*picker));
	if (auto sample = state.sample.TryGetPointer()) sample->color = picker->color;
}

void SceneColorPicker::SetStatus(std::string_view text) {
	if (auto label = status.TryGetPointer()) label->SetText(text);
	gg.CoutN(std::format("ColorPicker: {}", text));
}

void SceneColorPicker::Draw() {
	gg.DrawNode(ui);
}

void SceneColorPicker::OnResize(bool modeChanged_) {
	if (ui) ui->Resize(scene_ui::GalleryScale());
}
