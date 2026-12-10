#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_hdr.h"
#include "scene_ui.h"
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

	// fill default skin data
	auto& s = *defaultSkin;
	auto& p = tp_base;

	// default font
	s.font = font0;

	// labelButton
	{
		auto& o = s.labelButton;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = font0;
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// link
	{
		auto& o = s.link;
		o.normal.font = font0;
		o.normal.textColor = { 100, 180, 255, 255 };
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
		o.highlight = o.normal;
		o.highlight.textColor = xx::RGBA8_White;
		o.highlight.underlineThickness = 1.f;
	}

	// textInput
	{
		auto configure = [](xx::TextInputSkin& target, xx::LabelButtonSkin const& source) {
			target.background = source.background;
			target.paddings = source.paddings;
			target.font = source.font;
			target.colorplus = source.colorplus;
		};
		configure(s.textInput.normal, s.labelButton.normal);
		configure(s.textInput.highlight, s.labelButton.highlight);
		configure(s.textInput.dark, s.labelButton.dark);
	}

	// imageButton
	{
		auto& o = s.imageButton;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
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
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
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
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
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
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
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
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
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
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// colorPicker
	{
		auto& o = s.colorPicker;
		o.normal.background.frame = p.ui_panel;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_panel;
		o.normal.background.color = xx::RGBA8_White;
		o.normal.paddings = { 14, 14, 14, 14 };
		o.normal.font = font0;
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// scrollView
	{
		auto& o = s.scrollView.normal;
		o.background.frame = p.ui_panel;
		o.background.textureScale = { 3, 3 };
		o.background.center = p._scale9_ui_panel;
		o.background.color = xx::RGBA8_White;
		o.backgroundPaddings = { 4, 4, 4, 4 };
		o.scrollBarWidth = 16.f;
		o.scrollBarHeight = 16.f;
		o.scrollBarHorizontalAlpha = 1.f;
		o.scrollBarVerticalAlpha = 1.f;
		o.scrollBarTrack.frame = p.ui_slider_bar;
		o.scrollBarTrack.textureScale = { 3, 3 };
		o.scrollBarTrack.center = p._scale9_ui_slider_bar;
		o.scrollBarTrack.color = xx::RGBA8_White;
		o.scrollBarThumb.frame = p.ui_slider_block;
		o.scrollBarThumb.textureScale = { 3, 3 };
		o.scrollBarThumb.center = p._scale9_ui_slider_block;
		o.scrollBarThumb.color = xx::RGBA8_White;
		o.scrollBarColorplus = 0.35f;
		s.scrollView.highlight = o;
		s.scrollView.highlight.background.color = { 245, 250, 255, 255 };
		s.scrollView.highlight.colorplus = 1.35f;
		s.scrollView.highlight.scrollBarColorplus = 1.f;
		s.scrollView.dark = o;
		s.scrollView.dark.scrollBarColorplus = 0.175f;
		s.scrollView.dark.colorplus = 0.5f;
	}

	// fill default console skin data
	{
		auto& cs = *defaultConsoleSkin;
		cs = *defaultSkin;
		// Flat colors keep the console independent of the app skin art.
		auto flat = [&](xx::S9Cfg& cfg, xx::RGBA8 color) {
			cfg = {};
			cfg.frame = uiTextInputRect;
			cfg.center = { 0, 0, 1, 1 };
			cfg.textureScale = 1;
			cfg.color = color;
		};

		auto& sv = cs.scrollView.normal;
		flat(sv.background, { 16, 21, 30, 255 });
		sv.backgroundPaddings = {};
		sv.colorplus = 1.f;
		sv.scrollBarWidth = 12.f;
		sv.scrollBarHeight = 12.f;
		sv.scrollBarHorizontalAlpha = 1.f;
		sv.scrollBarVerticalAlpha = 1.f;
		flat(sv.scrollBarTrack, { 40, 48, 62, 255 });
		flat(sv.scrollBarThumb, { 120, 140, 170, 255 });
		sv.scrollBarColorplus = 1.f;
		cs.scrollView.highlight = cs.scrollView.dark = sv;

		auto& ti = cs.textInput.normal;
		flat(ti.background, { 30, 38, 52, 255 });
		ti.paddings = { 8, 14, 8, 14 };
		ti.font = cs.font;
		ti.textColor = xx::RGBA8_White;
		ti.placeholderColor = { 130, 140, 155, 255 };
		ti.caretColor = xx::RGBA8_White;
		ti.selectionColor = { 45, 100, 180, 180 };
		ti.colorplus = 1.f;
		cs.textInput.highlight = cs.textInput.dark = ti;

		auto& button = cs.labelButton.normal;
		flat(button.background, { 30, 38, 52, 255 });
		button.paddings = {};
		button.font = cs.font;
		button.colorplus = 1.f;
		cs.labelButton.highlight = cs.labelButton.dark = button;
		flat(cs.labelButton.highlight.background, { 40, 48, 62, 255 });
	}

	// init entry scene
	if (startWithChat) SwitchScene<SceneChat>();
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
		auto handled = (uiScene && uiScene->HandleESC())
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
