#include "pch.h"
#include "game.h"
#include "scene_hdr.h"
#include "scene_menu.h"

namespace {
	std::string NitsText(float nits) {
		return std::format("{:.{}f} nits", nits, nits >= 10.f ? 0 : 2);
	}

	void CenterButtonText(xx::LabelButton& button) {
		auto& label = button.RefText();
		auto const& paddings = button.skin->labelButton.normal.paddings;
		bool hasGlyph{};
		xx::XY glyphMin{}, glyphMax{};
		for (auto const& c : label.chars) {
			xx::XY min{ c.offset.x, c.offset.y };
			xx::XY max{
				c.offset.x + c.uvRect.w * label.baseScale,
				c.offset.y + c.uvRect.h * label.baseScale
			};
			if (!hasGlyph) {
				glyphMin = min;
				glyphMax = max;
				hasGlyph = true;
			}
			else {
				if (min.x < glyphMin.x) glyphMin.x = min.x;
				if (min.y < glyphMin.y) glyphMin.y = min.y;
				if (max.x > glyphMax.x) glyphMax.x = max.x;
				if (max.y > glyphMax.y) glyphMax.y = max.y;
			}
		}
		if (!hasGlyph) return;
		auto contentSize = button.size - paddings.Total();
		label.position = paddings.LeftBottom() + (contentSize - (glyphMax - glyphMin)) * 0.5f - glyphMin;
		label.FillTrans();
	}
}

void SceneHDR::Init() {
	ui.Emplace()->InitRoot(gg.scale);

	// Keep output controls independent of the test pattern.
	hdrPanel = ui->Make<xx::Node>();
	hdrPanel->Init(100, gg.p7 + XY{ 16, -16 });
	auto background = hdrPanel->Make<xx::Scale9>();
	xx::UVRect panelCenter;
	panelCenter = gg.tp_base._scale9_ui_panel;
	background->Init(100, 0, gg.a7, { hdrPanelWidth, 700 },
		gg.tp_base.ui_panel, panelCenter, { 3, 3 }, xx::RGBA8_White);
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -16 }, gg.a7, 26).SetText("HDR / output");

	auto makeButton = [&](XY position, XY fixedSize, char const* text) -> xx::Weak<xx::LabelButton> {
		auto& button = hdrPanel->Make<xx::LabelButton>();
		// Init with an auto-sized font first: fixedSize + fontSize asserts.
		button->Init(102, position, gg.a7, 20).SetTextFTR(text);
		button->fixedSize = fixedSize;
		button->FillTransRecursive();
		CenterButtonText(*button);
		return button;
	};
	static constexpr xx::DX11OutputMode modes[]{ xx::DX11OutputMode::Auto, xx::DX11OutputMode::SDR, xx::DX11OutputMode::HDR };
	for (size_t i = 0; i < outputModeButtons.size(); ++i) {
		outputModeButtons[i] = makeButton({ 16.f + 124.f * i, -60 }, { 112, 44 }, xx::DX11OutputModeName(modes[i]));
		outputModeButtons[i]->onClicked = [this, mode = modes[i]] { SetOutputMode(mode); };
	}
	vsyncButton = makeButton({ 16, -112 }, { 176, 44 }, "VSync: Off");
	vsyncButton->onClicked = [this] {
		gg.outputConfig.vsync = !gg.outputConfig.vsync;
		xx::DX11SetVSync(gg.outputConfig.vsync);
		gg.CoutN(std::format("VSync: {}", gg.outputConfig.vsync ? "on" : "off"));
		UpdateHDRControls(true);
	};
	patternButton = makeButton({ 204, -112 }, { 176, 44 }, "Show test");
	patternButton->onClicked = [this] {
		hdrPattern = !hdrPattern;
		gg.CoutN(std::format("HDR test: {}", hdrPattern ? "shown (steady patches)" : "hidden"));
		UpdateHDRControls(true);
	};
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -174 }, gg.a7, 18).SetText("Paper white (nits)");
	for (size_t i = 0; i < paperWhiteButtons.size(); ++i) {
		auto text = std::format("{}", static_cast<int>(paperWhitePresets[i]));
		paperWhiteButtons[i] = makeButton({ 16.f + 94.f * i, -202 }, { 86, 40 }, text.c_str());
		paperWhiteButtons[i]->onClicked = [this, i] {
			gg.outputConfig.paperWhiteNits = paperWhitePresets[i];
			xx::DX11SetPaperWhite(gg.outputConfig.paperWhiteNits);
			gg.CoutN(std::format("Paper white: {:.0f} nits", gg.outputConfig.paperWhiteNits));
			UpdateHDRControls(true);
		};
	}
	for (size_t i = 0; i < hdrStatusLabels.size(); ++i) {
		hdrStatusLabels[i] = hdrPanel->Make<xx::Label>();
		hdrStatusLabels[i]->Init(101, { 16, -264.f - 24.f * i }, gg.a7, 17);
	}
	fpsLabel = hdrPanel->Make<xx::Label>();
	fpsLabel->Init(101, { 16, -492 }, gg.a7, 22).SetText("fps = ");
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -534 }, gg.a7, 16).SetText("Patches use relative linear light.");
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -558 }, gg.a7, 16).SetText("HDR >1x needs an active HDR display.");
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -582 }, gg.a7, 16).SetText("Back to menu: button below or Esc.");

	auto backButton = makeButton({ 16, -628 }, { 364, 44 }, "Back to menu");
	backButton->onClicked = [] { gg.SwitchScene<SceneMenu>(); };

	// Labels and shader share the same patch positions in design units.
	hdrTest.Init();
	patternUI = ui->Make<xx::Node>();
	patternUI->Init(10, gg.p7);
	auto patchLabel = [&](XY position, float fontSize, std::string const& text, XY anchor) -> xx::Weak<xx::Label> {
		auto& label = patternUI->Make<xx::Label>();
		label->Init(11, position, anchor, fontSize).SetText(text);
		return label;
	};
	patchLabel({ HDRPattern::left, -24 }, 28, "STEADY HDR / LINEAR-LIGHT TEST", gg.a7);
	patchLabel({ HDRPattern::left, -72 }, 20, "GRAYSCALE / NEAR BLACK", gg.a7);
	for (size_t i = 0; i < HDRPattern::grayLevels.size(); ++i) {
		auto text = std::format("{:.6g}x", HDRPattern::grayLevels[i]);
		auto x = HDRPattern::PatchCenter(static_cast<unsigned>(i), 8);
		patchLabel({ x, -204 }, 17, text, gg.a8);
		grayNitsLabels[i] = patchLabel({ x, -228 }, 17, "", gg.a8);
	}
	patchLabel({ HDRPattern::left, -288 }, 20, "RGB PRIMARIES / 1x", gg.a7);
	static constexpr char const* primaries[]{ "RED 1x", "GREEN 1x", "BLUE 1x" };
	for (unsigned i = 0; i < 3; ++i) {
		patchLabel({ HDRPattern::PatchCenter(i, 3), -420 }, 20, primaries[i], gg.a8);
	}
	patchLabel({ HDRPattern::left, -504 }, 20, "WHITE / EXTENDED RANGE", gg.a7);
	for (unsigned i = 0; i < whiteNitsLabels.size(); ++i) {
		auto x = HDRPattern::PatchCenter(i, 4);
		patchLabel({ x, -644 }, 22, std::format("WHITE {}x", 1u << i), gg.a8);
		whiteNitsLabels[i] = patchLabel({ x, -674 }, 22, "", gg.a8);
	}
	patchLabel({ HDRPattern::left, -736 }, 18, "Nits are target white luminance; SDR may clip values above 1x.", gg.a7);
	UpdateHDRControls(true);

}

void SceneHDR::SetOutputMode(xx::DX11OutputMode mode) {
	if (!xx::DX11SetOutputMode(mode)) {
		gg.CoutN(std::format("Could not queue output request: {}", xx::DX11OutputModeName(mode)));
		return;
	}
	gg.outputConfig.mode = mode;
	gg.CoutN(std::format("Output request queued: {} (actual output updates next frame)", xx::DX11OutputModeName(mode)));
	UpdateHDRControls(true);
}

void SceneHDR::UpdateHDRControls(bool force) {
	if (!hdrPanel) return;
	auto info = xx::DX11GetOutputInfo();
	// Poll actual output after queued changes/monitor moves, but leave labels alone
	// until something changes. Label does not implement multiline text.
	if (!force && hdrControlsReady
		&& info.requested == lastOutputInfo.requested && info.format == lastOutputInfo.format
		&& info.colorSpace == lastOutputInfo.colorSpace && info.hdrActive == lastOutputInfo.hdrActive
		&& info.hdrAvailable == lastOutputInfo.hdrAvailable && info.vsync == lastOutputInfo.vsync
		&& info.tearingSupported == lastOutputInfo.tearingSupported
		&& info.paperWhiteNits == lastOutputInfo.paperWhiteNits && info.status == lastOutputInfo.status) return;
	hdrControlsReady = true;
	lastOutputInfo = info;

	static constexpr xx::DX11OutputMode modes[]{ xx::DX11OutputMode::Auto, xx::DX11OutputMode::SDR, xx::DX11OutputMode::HDR };
	for (size_t i = 0; i < outputModeButtons.size(); ++i) {
		outputModeButtons[i]->selected = gg.outputConfig.mode == modes[i];
		outputModeButtons[i]->FillTransRecursive();
	}
	vsyncButton->selected = gg.outputConfig.vsync;
	vsyncButton->SetTextFTR(gg.outputConfig.vsync ? "VSync: On" : "VSync: Off");
	CenterButtonText(vsyncButton.Value());
	patternButton->selected = hdrPattern;
	patternButton->SetTextFTR(hdrPattern ? "Hide test" : "Show test");
	CenterButtonText(patternButton.Value());
	for (size_t i = 0; i < paperWhiteButtons.size(); ++i) {
		paperWhiteButtons[i]->selected = gg.outputConfig.paperWhiteNits == paperWhitePresets[i];
		paperWhiteButtons[i]->FillTransRecursive();
	}
	patternUI->SetVisibleRecursive(hdrPattern);

	std::array<std::string, 9> text;
	text[0] = std::format("Request: {}{}", xx::DX11OutputModeName(gg.outputConfig.mode),
		info.requested != gg.outputConfig.mode ? " (queued)" : "");
	text[1] = std::format("Active: {}", info.hdrActive ? "HDR scRGB" : "SDR");
	text[2] = std::format("Buffer: {}", info.format == DXGI_FORMAT_R16G16B16A16_FLOAT ? "FP16 scRGB" : "RGBA8 SDR");
	text[3] = std::format("Color space: {}",
		info.colorSpace == DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709 ? "scRGB linear" : "SDR G22 P709");
	text[4] = std::format("Display HDR: {}", info.hdrAvailable ? "available" : "unavailable");
	text[5] = std::format("VSync: {} | Tearing: {}", info.vsync ? "on" : "off",
		info.tearingSupported && !info.vsync ? "allowed" : "off");
	text[6] = std::format("Paper white: {}", NitsText(info.paperWhiteNits));
	text[7] = std::format("Status: {}", info.status);
	auto used = xx::Label::Calc(17.f, hdrPanelWidth - 32.f, text[7]).len;
	if (used > 0 && static_cast<size_t>(used) < text[7].size()) {
		text[8] = text[7].substr(used);
		text[7].resize(used);
	}
	for (size_t i = 0; i < hdrStatusLabels.size(); ++i) {
		auto& label = *hdrStatusLabels[i];
		label.SetText(text[i]);
		// Keep unusually long driver status text within the panel as well.
		label.scale = std::min(1.f, (hdrPanelWidth - 32.f) / std::max(1.f, label.size.x));
		label.FillTrans();
	}
	for (size_t i = 0; i < grayNitsLabels.size(); ++i) {
		grayNitsLabels[i]->SetText(NitsText(HDRPattern::grayLevels[i] * info.paperWhiteNits));
	}
	for (unsigned i = 0; i < whiteNitsLabels.size(); ++i) {
		whiteNitsLabels[i]->SetText(NitsText((1u << i) * info.paperWhiteNits));
	}
	gg.CoutN(std::format("Output actual: request={} active={} vsync={} white={:.0f} nits displayHDR={} status={}",
		xx::DX11OutputModeName(info.requested), info.hdrActive ? "HDR scRGB" : "SDR", info.vsync ? "on" : "off",
		info.paperWhiteNits, info.hdrAvailable ? "yes" : "no", info.status));
}

void SceneHDR::Update() {
	UpdateHDRControls();
	if (lastFPS != gg.fps) {
		lastFPS = gg.fps;
		fpsLabel->SetText(std::format("fps = {}", lastFPS));
	}
}

void SceneHDR::Draw() {
	if (hdrPattern) {
		// Flush engine batches before binding the custom pattern pipeline.
		gg.ShaderEnd();
		xx::DX11SetScissorEnabled(false);
		xx::DX11GetContext()->OMSetBlendState(nullptr, nullptr, 0xffffffff);
		hdrTest.Draw(gg.size.x, gg.size.y);
		++gg.drawCall;
		gg.drawVerts += 3;
		gg.GLBlendFunc();
	}
	gg.DrawNode(ui);
}

void SceneHDR::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
	hdrPanel->Resize(gg.p7 + XY{ 16, -16 }, 1);
	patternUI->Resize(gg.p7, 1);
}

