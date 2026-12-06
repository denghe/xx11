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
	auto& s = *defaultSkin;
	auto& p = tp_base;

	// scale9
	{
		auto& o = s.scale9;
		o.background.frame = p.ui_panel;
		o.background.textureScale = { 3, 3 };
		o.background.center = p._scale9_ui_panel;
		o.background.color = xx::RGBA8_White;
	}

	// label
	{
		auto& o = s.label;
		o.font = font0;
	}

	// layouter
	{
		auto& o = s.layouter;
		o.font = font0;
	}

	// button
	{
		auto& o = s.button;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// labelButton
	{
		auto& o = s.labelButton;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = font0;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// imageButton
	{
		auto& o = s.imageButton;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// imageLabelButton
	{
		auto& o = s.imageLabelButton;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = font0;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// checkBox
	{
		auto& o = s.checkBox;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = font0;
		o.normal.icon0 = p.ui_checkbox_[0];
		o.normal.icon1 = p.ui_checkbox_[1];
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// dropDownList
	{
		auto& o = s.dropDownList;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.normal.popup.frame = p.ui_panel;
		o.normal.popup.textureScale = { 3, 3 };
		o.normal.popup.center = p._scale9_ui_panel;
		o.normal.popup.color = xx::RGBA8_White;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = font0;
		o.normal.icon = p.ui_dropdownlist_icon;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// dropDownListItem
	{
		auto& o = s.dropDownListItem;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = font0;
		o.normal.icon = p.ui_dropdownlist_head;
		o.normal.textColor = xx::RGBA8_White;
		o.normal.markerColor = xx::RGBA8_White;
		o.normal.selectedMarkerColor = xx::RGBA8_Green;
		o.highlight = o.normal;
		o.highlight.textColor = { 200, 100, 100, 255 };
	}

	// slider
	{
		auto& o = s.slider;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.normal.bar.frame = p.ui_slider_bar;
		o.normal.bar.textureScale = { 3, 3 };
		o.normal.bar.center = p._scale9_ui_slider_bar;
		o.normal.bar.color = xx::RGBA8_White;
		o.normal.block.frame = p.ui_slider_block;
		o.normal.block.textureScale = { 3, 3 };
		o.normal.block.center = p._scale9_ui_slider_block;
		o.normal.block.color = xx::RGBA8_White;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = font0;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// scrollView
	{
		auto& o = s.scrollView;
		o.background.frame = p.ui_panel;
		o.background.textureScale = { 3, 3 };
		o.background.center = p._scale9_ui_panel;
		o.background.color = xx::RGBA8_White;
		o.backgroundPaddings = { 4, 4, 4, 4 };
		o.scrollbar.width = 16.f;
		o.scrollbar.height = 16.f;
		o.scrollbar.horizontalAlpha = 1.f;
		o.scrollbar.verticalAlpha = 1.f;
		o.scrollbar.idleBrightness = 0.35f;
		o.scrollbar.focusedBrightness = 1.f;
		o.scrollbar.disabledBrightness = 0.5f;
		o.scrollbar.normal.track.frame = p.ui_slider_bar;
		o.scrollbar.normal.track.textureScale = { 3, 3 };
		o.scrollbar.normal.track.center = p._scale9_ui_slider_bar;
		o.scrollbar.normal.track.color = xx::RGBA8_White;
		o.scrollbar.normal.thumb.frame = p.ui_slider_block;
		o.scrollbar.normal.thumb.textureScale = { 3, 3 };
		o.scrollbar.normal.thumb.center = p._scale9_ui_slider_block;
		o.scrollbar.normal.thumb.color = xx::RGBA8_White;
		o.scrollbar.highlight = o.scrollbar.normal;
	}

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
