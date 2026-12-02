#include "pch.h"
#include "game.h"
#include "monster.h"
#include "render_smoke.h"
#include "ui_input_smoke.h"
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
Game gg;

namespace {
	char const* OutputModeName(xx::DX11OutputMode mode) {
		switch (mode) {
		case xx::DX11OutputMode::SDR: return "SDR";
		case xx::DX11OutputMode::HDR: return "HDR";
		default: return "Auto";
		}
	}

	std::string NitsText(float nits) {
		char text[48];
		std::snprintf(text, sizeof(text), nits >= 10.f ? "%.0f nits" : "%.2f nits", nits);
		return text;
	}

	void CenterButtonText(xx::LabelButton& button) {
		auto& label = button.At<xx::Label>(0);
		auto const& paddings = button.GetCfg()->paddings;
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

int32_t main(int argc, char** argv) {
	for (int i = 1; i < argc; ++i) {
		if (std::string_view(argv[i]) == "--triangle") return RunRenderSmoke(argc, argv);
		if (std::string_view(argv[i]) == "--ui-input-smoke") return ui_input_smoke::Run(gg);
	}
	for (int i = 1; i < argc; ++i) {
		auto arg = std::string_view(argv[i]);
		if (arg == "--sdr") gg.outputConfig.mode = xx::DX11OutputMode::SDR;
		else if (arg == "--hdr") gg.outputConfig.mode = xx::DX11OutputMode::HDR;
		else if (arg == "--auto") gg.outputConfig.mode = xx::DX11OutputMode::Auto;
		else if (arg == "--vsync") gg.outputConfig.vsync = true;
		else if (arg == "--test") gg.hdrPattern = true;
		else if (arg == "--seconds") {
			if (++i >= argc) {
				std::printf("--seconds requires a positive duration in seconds\n");
				return 1;
			}
			char* end{};
			errno = 0;
			gg.runSeconds = std::strtod(argv[i], &end);
			if (end == argv[i] || *end || errno == ERANGE || !std::isfinite(gg.runSeconds) || gg.runSeconds <= 0) {
				std::printf("Invalid --seconds value: %s\n", argv[i]);
				return 1;
			}
		}
		else if (arg == "--help") {
			std::printf("examples_window [--auto|--sdr|--hdr] [--vsync] [--test] [--seconds N]\n"
				"Defaults: Auto, VSync off, paper white 203 nits, original scene.\n"
				"--test shows steady sample-only HDR patches; Hide test restores the scene.\n"
				"--triangle forwards all arguments to RunRenderSmoke.\n"
				"--ui-input-smoke checks UI hover priority and capture without creating a window.\n");
			return 0;
		}
		else {
			std::printf("Unknown option: %s (use --help)\n", argv[i]);
			return 1;
		}
	}
	std::printf("Output request=%s vsync=%s white=%.0f nits test=%s seconds=%.2f\n",
		OutputModeName(gg.outputConfig.mode), gg.outputConfig.vsync ? "on" : "off",
		gg.outputConfig.paperWhiteNits, gg.hdrPattern ? "shown" : "hidden (--test to show)", gg.runSeconds);
	return gg.Run();
}

void Game::Init() {
	DisableIME();
	title = "examples_window";
	windowSize = designSize = { 1280, 800 };
}

void Game::GLInit() {
	// load res
	pics.heart = LoadTexture("res/heart.png");
	pics.tiled9 = LoadTexture("res/tiled9.png");
	wavs.heart_jump = LoadSoundSource("res/heart_jump.opus");
	wavs.bgm1 = LoadSoundSource("res/bgm1.opus");

	// init cam
	cam.Init(scale, 1.f, {});

	// init ui
	ui.Emplace()->InitRoot(scale);

	sceneUI = ui->Make<xx::Node>();
	sceneUI->Init();
	sceneUI->Make<xx::Label>()->Init(1, p5 + XY{ 0, -69 }, a5, 48)("hi");

	sceneUI->Make<xx::LabelButton>()->Init(2, p5 + XY{ 0, 60 }, a5, 48)("change color!!!").onClicked = [this] {
		heart->ChangeColor();
	};

	sceneUI->Make<xx::LabelButton>()->Init(3, p5 + XY{ 0, 0 }, a5, 48)("change anim").onClicked = [this] {
		heart->ChangeAnim();
	};

	sceneUI->Make<xx::LabelButton>()->Init(4, p5 + XY{ 0, -60 }, a5, 48)("change bg").onClicked = [this] {
		bgChanged = !bgChanged;
		if (bgChanged) {
			GenTiledBG();
		}
	};

	// An upper-left panel, independent of the original scene and camera.
	hdrPanel = ui->Make<xx::Node>();
	hdrPanel->Init(100, p7 + XY{ 16, -16 });
	hdrPanel->Make<xx::Scale9>()->Init(100, 0, a7, { hdrPanelWidth, 628 });
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -16 }, a7, 26)("HDR / output");

	xx::Shared<xx::Scale9Config> normal, highlight;
	normal.Emplace(*embed.cfg_s9bN);
	highlight.Emplace(*embed.cfg_s9bH);
	normal->paddings = highlight->paddings = { 8, 12, 8, 12 };
	auto makeButton = [&](XY position, XY fixedSize, char const* text) -> xx::Weak<xx::LabelButton> {
		auto& button = hdrPanel->Make<xx::LabelButton>();
		// Init with an auto-sized font first: fixedSize + fontSize asserts.
		button->Init(102, position, a7, 20, {}, normal, highlight)(text);
			button->fixedSize = fixedSize;
			button->ApplyCfg();
			CenterButtonText(*button);
			return button;
	};
	static constexpr xx::DX11OutputMode modes[]{ xx::DX11OutputMode::Auto, xx::DX11OutputMode::SDR, xx::DX11OutputMode::HDR };
	for (size_t i = 0; i < outputModeButtons.size(); ++i) {
		outputModeButtons[i] = makeButton({ 16.f + 124.f * i, -60 }, { 112, 44 }, OutputModeName(modes[i]));
		outputModeButtons[i]->onClicked = [this, mode = modes[i]] { SetOutputMode(mode); };
	}
	vsyncButton = makeButton({ 16, -112 }, { 176, 44 }, "VSync: Off");
	vsyncButton->onClicked = [this] {
		outputConfig.vsync = !outputConfig.vsync;
		xx::DX11SetVSync(outputConfig.vsync);
		std::printf("VSync: %s\n", outputConfig.vsync ? "on" : "off");
		UpdateHDRControls(true);
	};
	patternButton = makeButton({ 204, -112 }, { 176, 44 }, "Show test");
	patternButton->onClicked = [this] {
		hdrPattern = !hdrPattern;
		std::printf("HDR test: %s\n", hdrPattern ? "shown (steady patches)" : "hidden (original scene)");
		UpdateHDRControls(true);
	};
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -174 }, a7, 18)("Paper white (nits)");
	for (size_t i = 0; i < paperWhiteButtons.size(); ++i) {
		auto text = std::to_string(static_cast<int>(paperWhitePresets[i]));
		paperWhiteButtons[i] = makeButton({ 16.f + 94.f * i, -202 }, { 86, 40 }, text.c_str());
		paperWhiteButtons[i]->onClicked = [this, i] {
			outputConfig.paperWhiteNits = paperWhitePresets[i];
			xx::DX11SetPaperWhite(outputConfig.paperWhiteNits);
			std::printf("Paper white: %.0f nits\n", outputConfig.paperWhiteNits);
			UpdateHDRControls(true);
		};
	}
	for (size_t i = 0; i < hdrStatusLabels.size(); ++i) {
		hdrStatusLabels[i] = hdrPanel->Make<xx::Label>();
		hdrStatusLabels[i]->Init(101, { 16, -264.f - 24.f * i }, a7, 17)
			.SetBorder(xx::RGBA8_Black, 1.f);
	}
	fpsLabel = hdrPanel->Make<xx::Label>();
	fpsLabel->Init(101, { 16, -492 }, a7, 22)("fps = ");
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -534 }, a7, 16)("Patches use relative linear light.");
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -558 }, a7, 16)("HDR >1x needs an active HDR display.");
	hdrPanel->Make<xx::Label>()->Init(101, { 16, -582 }, a7, 16)("Hide test to use the original scene.");

	// Labels and shader share the same patch positions in design units.
	hdrTest.Init();
	patternUI = ui->Make<xx::Node>();
	patternUI->Init(10, p7);
	auto patchLabel = [&](XY position, float fontSize, std::string const& text, XY anchor) -> xx::Weak<xx::Label> {
		auto& label = patternUI->Make<xx::Label>();
		label->Init(11, position, anchor, fontSize)(text);
		return label;
	};
	patchLabel({ HDRPattern::left, -24 }, 28, "STEADY HDR / LINEAR-LIGHT TEST", a7);
	patchLabel({ HDRPattern::left, -72 }, 20, "GRAYSCALE / NEAR BLACK", a7);
	for (size_t i = 0; i < HDRPattern::grayLevels.size(); ++i) {
		char text[32];
		std::snprintf(text, sizeof(text), "%gx", HDRPattern::grayLevels[i]);
		auto x = HDRPattern::PatchCenter(static_cast<unsigned>(i), 8);
		patchLabel({ x, -204 }, 17, text, a8);
		grayNitsLabels[i] = patchLabel({ x, -228 }, 17, "", a8);
	}
	patchLabel({ HDRPattern::left, -288 }, 20, "RGB PRIMARIES / 1x", a7);
	static constexpr char const* primaries[]{ "RED 1x", "GREEN 1x", "BLUE 1x" };
	for (unsigned i = 0; i < 3; ++i) {
		patchLabel({ HDRPattern::PatchCenter(i, 3), -420 }, 20, primaries[i], a8);
	}
	patchLabel({ HDRPattern::left, -504 }, 20, "WHITE / EXTENDED RANGE", a7);
	for (unsigned i = 0; i < whiteNitsLabels.size(); ++i) {
		auto x = HDRPattern::PatchCenter(i, 4);
		patchLabel({ x, -644 }, 22, "WHITE " + std::to_string(1u << i) + "x", a8);
		whiteNitsLabels[i] = patchLabel({ x, -674 }, 22, "", a8);
	}
	patchLabel({ HDRPattern::left, -736 }, 18, "Nits are target white luminance; SDR may clip values above 1x.", a7);
	UpdateHDRControls(true);

	// init logic
	heart.Emplace()->Init(pics.heart);

	// init tiled bg
	GenTiledBG();

	// play bgm
	PlayMusic(wavs.bgm1, 0.5f);
}

void Game::SetOutputMode(xx::DX11OutputMode mode) {
	if (!xx::DX11SetOutputMode(mode)) {
		std::printf("Could not queue output request: %s\n", OutputModeName(mode));
		return;
	}
	outputConfig.mode = mode;
	std::printf("Output request queued: %s (actual output updates next frame)\n", OutputModeName(mode));
	UpdateHDRControls(true);
}

void Game::UpdateHDRControls(bool force) {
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
		outputModeButtons[i]->selected = outputConfig.mode == modes[i];
		outputModeButtons[i]->ApplyCfg();
	}
	vsyncButton->selected = outputConfig.vsync;
		(*vsyncButton)(outputConfig.vsync ? "VSync: On" : "VSync: Off");
		CenterButtonText(vsyncButton.Value());
		patternButton->selected = hdrPattern;
		(*patternButton)(hdrPattern ? "Hide test" : "Show test");
		CenterButtonText(patternButton.Value());
	for (size_t i = 0; i < paperWhiteButtons.size(); ++i) {
		paperWhiteButtons[i]->selected = outputConfig.paperWhiteNits == paperWhitePresets[i];
		paperWhiteButtons[i]->ApplyCfg();
	}
	sceneUI->SetVisibleRecursive(!hdrPattern);
	sceneUI->SetEnabledRecursive(!hdrPattern);
	patternUI->SetVisibleRecursive(hdrPattern);

	std::array<std::string, 9> text;
	text[0] = std::string("Request: ") + OutputModeName(outputConfig.mode)
		+ (info.requested != outputConfig.mode ? " (queued)" : "");
	text[1] = std::string("Active: ") + (info.hdrActive ? "HDR scRGB" : "SDR");
	text[2] = std::string("Buffer: ") + (info.format == DXGI_FORMAT_R16G16B16A16_FLOAT ? "FP16 scRGB" : "RGBA8 SDR");
	text[3] = std::string("Color space: ")
		+ (info.colorSpace == DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709 ? "scRGB linear" : "SDR G22 P709");
	text[4] = std::string("Display HDR: ") + (info.hdrAvailable ? "available" : "unavailable");
	text[5] = std::string("VSync: ") + (info.vsync ? "on" : "off")
		+ " | Tearing: " + (info.tearingSupported && !info.vsync ? "allowed" : "off");
	text[6] = "Paper white: " + NitsText(info.paperWhiteNits);
	text[7] = "Status: " + info.status;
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
	std::printf("Output actual: request=%s active=%s vsync=%s white=%.0f nits displayHDR=%s status=%s\n",
		OutputModeName(info.requested), info.hdrActive ? "HDR scRGB" : "SDR", info.vsync ? "on" : "off",
		info.paperWhiteNits, info.hdrAvailable ? "yes" : "no", info.status.c_str());
}

void Game::GenTiledBG() {
#if 1
	XYi gridSize{ 4096, 4096 };
	XYi tiledTexSize{ (gridSize.x + 7) & ~7u, (gridSize.y + 7) & ~7u };
	tiledBGScale = designSize.y / (float)gridSize.y / 32;
	xx::CoutN("gridSize: ", gridSize.x, " x ", gridSize.y);
	xx::CoutN("tiledBGScale: ", tiledBGScale);
	auto secs = xx::NowEpochSeconds();
	auto d = std::make_unique<std::array<uint8_t, 2>[]>(tiledTexSize.x * tiledTexSize.y);
	for (int y = 0; y < gridSize.y; ++y) {
		for (int x = 0; x < gridSize.x; ++x) {
			auto idx = (uint8_t)rnd.Next<int32_t>(0, 9);
			auto color = (uint8_t)rnd.Next<int32_t>(0, 256);
			d[y * tiledTexSize.x + x] = { idx, color };
		}
	}
#else
	// ensure content order
	XYi gridSize{ 9, 9 };
	XYi tiledTexSize{ (gridSize.x + 7) & ~7u, (gridSize.y + 7) & ~7u };
	tiledBGScale = designSize.y / (float)gridSize.y / 32;
	xx::CoutN("gridSize: ", gridSize.x, " x ", gridSize.y);
	xx::CoutN("tiledBGScale: ", tiledBGScale);
	auto secs = xx::NowEpochSeconds();
	auto d = std::make_unique<std::array<uint8_t, 2>[]>(tiledTexSize.x * tiledTexSize.y);
	for (int y = 0; y < gridSize.y; ++y) {
		for (int x = 0; x < gridSize.x; ++x) {
			auto idx = (uint8_t)y;
			auto color = (uint8_t)((x+1) / 10.f * 255.f);
			d[y * tiledTexSize.x + x] = { idx, color };
		}
	}
#endif
	xx::CoutN("rnd fill data. secs = ", xx::NowEpochSeconds(secs));
	tiledData.Emplace(xx::LoadGLTiledTexture(d.get(), tiledTexSize.x, tiledTexSize.y, gridSize));
	xx::CoutN("load texture. secs = ", xx::NowEpochSeconds(secs));
}

void Game::Update() {
	if (!runClockStarted) {
		runClockStarted = true;
		runStartTime = time;
	}
	if (runSeconds > 0 && time - runStartTime >= runSeconds) {
		std::printf("Timed run complete: %.2f seconds\n", time - runStartTime);
		running = false;
		return;
	}
	UpdateHDRControls();
#if 0
	for (int i = 0; i <= GLFW_GAMEPAD_BUTTON_LAST; ++i) {
		xx::Cout(joy.btns[i].pressed, " ");
	}
	for (int i = 0; i <= GLFW_GAMEPAD_AXIS_LAST; ++i) {
		xx::Cout(joy.axes[i], " ");
	}
	xx::CoutN();
#endif

	// handle inputs
	if (keyboard[GLFW_KEY_ESCAPE]) {
		running = false;
		return;
	}
	if (hdrPattern) {
		// Flush engine batches before binding a custom pipeline. No scene animation
		// or camera input changes these patches while the test is visible.
		ShaderEnd();
		xx::DX11SetScissorEnabled(false);
		xx::DX11GetContext()->OMSetBlendState(nullptr, nullptr, 0xffffffff);
		hdrTest.Draw(size.x, size.y);
		++drawCall;
		drawVerts += 3;
		GLBlendFunc();	// restore the ordinary blend before any UI batches
		DrawNode(ui);
		return;
	}
	if (mouse[GLFW_MOUSE_BUTTON_WHEEL_UP](0.01f)
		|| keyboard[GLFW_KEY_Z](0.01f)
		|| joy.btns[GLFW_GAMEPAD_BUTTON_A](0.01f)
		) {
		cam.SetLogicScale(cam.logicScale + 0.001f);
	}
	if (mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN](0.01f)
		|| keyboard[GLFW_KEY_X](0.01f)
		|| joy.btns[GLFW_GAMEPAD_BUTTON_B](0.01f)
		) {
		cam.SetLogicScale(cam.logicScale - 0.001f);
	}

	// logic update
	heart->Update();


	// bg update & draw
	if (bgChanged) {
		Tiled().Alloc(pics.tiled9.tex, tiledData)->Fill(0, tiledBGScale * cam.scale, 32.f);
	}
	else {
		bgOffset += XY{ 0.5f, 0.5f } * delta;
		QuadEx().DrawFrame(pics.heart
			, { 0.f, 0.f }
			, designSize.x / pics.heart.uvRect.w * cam.scale
			, 100
			, bgOffset
			, 0.f
			, 0.5f
		);
	}

	heart->Draw();
	DrawNode(ui);
}

void Game::Delay() {
#if 0
	// for power saving, fps limit
	SleepSecs(cDelta - (xx::PlatformTime() - time));
#endif
}

void Game::OnResize(bool modeChanged_) {
	if (ui) {
		ui->Resize(scale);
		hdrPanel->Resize(p7 + XY{ 16, -16 }, 1);
		patternUI->Resize(p7, 1);
	}
	cam.SetBaseScale(scale);
}

void Game::Stat() {
#if 0
	xx::CoutN("drawFPS = ", drawFPS, " drawCall = "
		, drawCall, " drawVerts = ", drawVerts
		, " delayUpdates.len = ", delayUpdates.len
	);
#endif
	fpsLabel->SetText("fps = " + std::to_string(drawFPS));
	UpdateHDRControls();
	auto info = xx::DX11GetOutputInfo();
	std::printf("t=%.1fs fps=%d request=%s active=%s vsync=%s white=%.0f nits test=%s status=%s\n",
		time - runStartTime, static_cast<int>(drawFPS), OutputModeName(info.requested),
		info.hdrActive ? "HDR scRGB" : "SDR", info.vsync ? "on" : "off", info.paperWhiteNits,
		hdrPattern ? "shown" : "hidden", info.status.c_str());
	std::fflush(stdout);
}
