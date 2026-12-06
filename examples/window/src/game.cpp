#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_hdr.h"
#include "scene_ui.h"
#include "scene_frames.h"
#include "scene_frames_gpu.h"
#include "scene_model_viewer.h"
#include <tp_base_font0_chars.h>

Game gg;

void Game::Init() {
	DisableIME();
	title = "examples_window";
	windowSize = designSize = { 1280, 800 };
}

void Game::GLInit() {
	// load pics

	// load texture packer s
	auto&& resRootPath = std::filesystem::current_path() / u8"res";
	tp_base.Load(resRootPath);
	// ... load more tps here
	// todo: combine tex cross tp_xxxx

	// init bmfont by tp_base.fonts
	constexpr auto charCount = std::size(tp_base_font0_chars);
	static_assert(std::tuple_size_v<decltype(Tp_base::font0_)> == charCount);
	font0.Emplace()->Init(tp_base.font0_.data(), charCount, tp_base_font0_chars);
	font2.Emplace()->Init(tp_base.font2_.data(), charCount, tp_base_font0_chars);

	// fill default skin data
	defaultSkin->font = font0;

	defaultSkin->cfg_s9.frame = tp_base.ui_s9;
	defaultSkin->cfg_s9.center = tp_base._scale9_ui_s9;

	defaultSkin->cfg_s9_button_normal.frame = tp_base.ui_button_n;
	defaultSkin->cfg_s9_button_normal.center = tp_base._scale9_ui_button_n;

	defaultSkin->cfg_s9_button_highlight.frame = tp_base.ui_button_h;
	defaultSkin->cfg_s9_button_highlight.center = tp_base._scale9_ui_button_h;

	defaultSkin->cfg_s9_panel_bg.frame = tp_base.ui_panel;
	defaultSkin->cfg_s9_panel_bg.center = tp_base._scale9_ui_panel;

	defaultSkin->cfg_slider_bar.frame = tp_base.ui_slider_bar;
	defaultSkin->cfg_slider_bar.center = tp_base._scale9_ui_slider_bar;

	defaultSkin->cfg_s9_slider_block.frame = tp_base.ui_slider_block;
	defaultSkin->cfg_s9_slider_block.center = tp_base._scale9_ui_slider_block;

	defaultSkin->cfg_scrollbar.track.frame = tp_base.ui_slider_bar;
	defaultSkin->cfg_scrollbar.track.center = tp_base._scale9_ui_slider_bar;
	defaultSkin->cfg_scrollbar.thumb.frame = tp_base.ui_slider_block;
	defaultSkin->cfg_scrollbar.thumb.center = tp_base._scale9_ui_slider_block;

	defaultSkin->checkbox_icon0 = tp_base.ui_checkbox_[0];
	defaultSkin->checkbox_icon1 = tp_base.ui_checkbox_[1];

	defaultSkin->dropdownlist_icon = tp_base.ui_dropdownlist_icon;
	defaultSkin->dropdownlist_head = tp_base.ui_dropdownlist_head;


	// init entry scene
	if (startWithModelViewer) SwitchScene<SceneModelViewer>();
	else if (startWithGpuFrames) SwitchScene<SceneFramesGpu>();
	else if (startWithFrames) SwitchScene<SceneFrames>();
	else if (startWithUI) SwitchScene<SceneUI>();
	else if (startWithHDR) SwitchScene<SceneHDR>();
	else SwitchScene<SceneMenu>();
}

void Game::Update() {
	if (!runClockStarted) {
		runClockStarted = true;
		runStartTime = time;
	}
	if (runSeconds > 0 && time - runStartTime >= runSeconds) {
		std::println("Timed run complete: {:.2f} seconds", time - runStartTime);
		running = false;
		return;
	}

	auto escape = bool(keyboard[GLFW_KEY_ESCAPE]);
	if (escape && !escapeDown) {
		auto uiScene = dynamic_cast<SceneUI*>(scene.pointer);
		if (!uiScene || !uiScene->HandleESC()) {
			if (dynamic_cast<SceneMenu*>(scene.pointer)) {
				running = false;
				return;
			}
			SwitchScene<SceneMenu>();
		}
	}
	escapeDown = escape;

	if (scene) {
		scene->Update();
		scene->Draw();
	}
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
	std::println("t={:.1f}s fps={} drawCall={} drawVerts={} delayUpdates.len={} "
		"request={} active={} vsync={} white={:.0f} nits status={}",
		time - runStartTime, fps, drawCall, drawVerts, delayUpdates.len,
		xx::DX11OutputModeName(info.requested),
		info.hdrActive ? "HDR scRGB" : "SDR", info.vsync ? "on" : "off", info.paperWhiteNits,
		info.status);
	std::cout.flush();
}

void Game::OnResize(bool modeChanged_) {
	if (scene) scene->OnResize(modeChanged_);
}

void Game::OnFocus(bool focused_) {
	if (scene) scene->OnFocus(focused_);
}

void Game::OnExit() {
	delayUpdates.Clear();
	ShaderEnd();
	uiHandler.Reset();
	scene.Reset();
	oldScene.Reset();
}
