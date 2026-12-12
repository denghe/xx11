#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_hdr.h"
#include "scene_ui.h"
#include "scene_ui_window.h"
#include "scene_ui_colorpicker.h"
#include "scene_frames.h"
#include "scene_frames_gpu.h"
#include "scene_model_viewer.h"
#include "scene_spreadsheet.h"
#include "scene_chat.h"
#include <../tp_base/tp_base_font0_chars.h>

Game gg;

void Game::Init() {
	title = "examples_window";
	windowSize = designSize = { 1280, 800 };
	CoutN(std::filesystem::current_path());
}

void Game::GLInit() {
	SetMinimumWindowSize();

	// load single files
	pics.tiled9 = LoadTexture("res/tiled9.png");
	wavs.heart_jump = LoadSoundSource("res/heart_jump.opus");
	wavs.bgm1 = LoadSoundSource("res/bgm1.opus");

	// load texture packer s
	auto&& resRootPath = std::filesystem::current_path() / u8"res";
	tp_base.Load(resRootPath);
	tp_res.Load(resRootPath);
	// ... load more tps here

	// combine tex cross tp_xxxx
	xx::RectPacker rp;
	rp.AddFramePointsToFS(tp_base);
	rp.AddFramePointsToFS(tp_res);
	rp.AddFramePointsToFS(uiColorPickerFrames);
	rp.AutoPack();

	// replace "system" frame for combine tex
	uiTextInputRect = tp_base.ui_dot;
	uiCursor_arrow = tp_base.ui_cursor_arrow;
	uiCursor_hand = tp_base.ui_cursor_hand;
	uiCursor = uiCursor_arrow;

	// init bmfont by tp_base.fonts
	constexpr auto charCount = std::size(tp_base_font0_chars);
	static_assert(std::tuple_size_v<decltype(Tp_base::font0_)> == charCount);
	static_assert(std::tuple_size_v<decltype(Tp_base::font2_)> == charCount);
	font0.Emplace()->Init(tp_base.font0_.data(), charCount, tp_base_font0_chars);
	font2.Emplace()->Init(tp_base.font2_.data(), charCount, tp_base_font0_chars);

	// Initialize the system console skin from the app skin resources before the app skin.
	auto& p = tp_base;
	xx::S9Cfg button{ p.ui_button_n, 3, p._scale9_ui_button_n};
	xx::S9Cfg panel{ p.ui_panel, 3, p._scale9_ui_panel };
	xx::S9Cfg bar{ p.ui_slider_bar, 3, p._scale9_ui_slider_bar };
	xx::S9Cfg block{ p.ui_slider_block, 3, p._scale9_ui_slider_block };
	defaultConsoleSkin->FillSettings(font0, xx::RGBA8_White, button, { 10, 20, 10, 20 }, 1.f, 3.5f, .5f,
		panel, bar, block, p.ui_checkbox_[0], p.ui_checkbox_[1], p.ui_dropdownlist_icon, p.ui_dropdownlist_head);

	// Copy console defaults, then apply the tp_skin1 appearance.
	*defaultSkin = *defaultConsoleSkin;
	// The window image includes its title bar and content frame in one nine-slice.
	defaultSkin->window.background = { p.ui_window_background_s9, 1, p._scale9_ui_window_background_s9 };
	defaultSkin->window.titleHeight = 64;
	defaultSkin->window.titlePaddings = { 8, 8, 8, 24 };
	defaultSkin->window.contentPaddings = { 8, 24, 24, 24 };

	// init entry scene
	if (startWithUIWindow) SwitchScene<SceneUIWindow>();
	else if (startWithChat) SwitchScene<SceneChat>();
	else if (startWithSpreadsheet) SwitchScene<SceneSpreadsheet>();
	else if (startWithModelViewer) SwitchScene<SceneModelViewer>();
	else if (startWithGpuFrames) SwitchScene<SceneFramesGpu>();
	else if (startWithFrames) SwitchScene<SceneFrames>();
	else if (startWithUI) SwitchScene<SceneUI>();
	else if (startWithColorPicker) SwitchScene<SceneColorPicker>();
	else if (startWithHDR) SwitchScene<SceneHDR>();
	else SwitchScene<SceneMenu>();
}

void Game::Update() {
	if (!runClockStarted) {
		runClockStarted = true;
		runStartTime = time;
	}
	if (runSeconds > 0 && time - runStartTime >= runSeconds) {
		CoutN(std::format("Timed run complete: {:.2f} seconds", time - runStartTime));
		running = false;
		return;
	}

	auto escape = bool(keyboard[GLFW_KEY_ESCAPE]);
	if (escape && !escapeDown) {
		auto uiScene = dynamic_cast<SceneUI*>(scene.pointer);
		auto spreadsheetScene = dynamic_cast<SceneSpreadsheet*>(scene.pointer);
		auto windowScene = dynamic_cast<SceneUIWindow*>(scene.pointer);
		auto handled = (uiScene && uiScene->HandleESC())
			|| (windowScene && windowScene->HandleESC())
			|| (spreadsheetScene && spreadsheetScene->HandleESC());
		if (!handled) {
			if (dynamic_cast<SceneMenu*>(scene.pointer)) {
				running = false;
				return;
			}
			SwitchScene<SceneMenu>();
		}
	}
	escapeDown = escape;

	if (scene) scene->Update();
}

void Game::Draw() {
	if (scene) scene->Draw();
}

void Game::Delay() {
#if 0
	// for power saving, fps limit
	SleepSecs(cDelta - (xx::PlatformTime() - time));
#endif
}

void Game::Stat() {
	fps = drawFPS;
	auto info = xx::DX11GetOutputInfo();
	CoutN(std::format("t={:.1f}s fps={} drawCall={} drawVerts={} delayUpdates.len={} "
		"request={} active={} vsync={} white={:.0f} nits status={}",
		time - runStartTime, fps, drawCall, drawVerts, delayUpdates.len,
		xx::DX11OutputModeName(info.requested),
		info.hdrActive ? "HDR scRGB" : "SDR", info.vsync ? "on" : "off", info.paperWhiteNits,
		info.status));
	xx::CoutFlush();
}

void Game::OnResize(bool modeChanged_) {
	if (scene) scene->OnResize(modeChanged_);
}

void Game::OnFocus(bool focused_) {
	if (scene) scene->OnFocus(focused_);
}

void Game::OnMouseWheel(double xoffset, double yoffset) {
	if (scene) scene->OnMouseWheel(xoffset, yoffset);
}

void Game::OnExit() {
	delayUpdates.Clear();
	ShaderEnd();
	uiHandler.Reset();
	scene.Reset();
	oldScene.Reset();
}
