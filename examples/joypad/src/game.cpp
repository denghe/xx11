#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_keymap.h"
#include "scene_keymap_editor.h"
#include "scene_joyanim.h"
#include "scene_border_s9_test.h"
#include "scene_s9b_test.h"
#include "keymap_layout.h"
#include <tp_base_font0_chars.h>

Game gg;

void Game::Init() {
	title = "examples_joypad";
	windowSize = designSize = { 1280, 800 };
	SetDefaultGLClearColor({16, 24, 36, 255});
}

void Game::GLInit() {
	SetMinimumWindowSize({1024, 640});

	// load texture packer s
	auto&& resRootPath = std::filesystem::current_path() / u8"res";
	tp_base.Load(resRootPath);
	tp_joykb.Load(resRootPath);
	tp_skin1.Load(resRootPath);
	// ... load more tps here

	// combine tp_xxxxs into 1 atlas( auto replace origin Frame )
	xx::RectPacker rp;
	rp.AddFramePointsToFS(tp_base);
	rp.AddFramePointsToFS(tp_joykb);
	rp.AddFramePointsToFS(tp_skin1);
	// ... add more tps here
	rp.AutoPack();

	// Set the UI frames from the atlas.
	uiTextInputRect = tp_base.ui_dot;
	uiCursor_arrow = tp_base.ui_cursor_arrow;
	uiCursor_hand = tp_base.ui_cursor_hand;
	uiCursor = uiCursor_arrow;

	// fill default skin data
	auto& s = *defaultSkin;
	auto& p = tp_base;

	// default font
	constexpr auto charCount = std::size(tp_base_font0_chars);
	static_assert(std::tuple_size_v<decltype(Tp_base::font0_)> == charCount);
	s.font.Emplace()->Init(tp_base.font0_.data(), charCount, tp_base_font0_chars);

	// labelButton
	{
		auto& o = s.labelButton;
		o.normal.background.frame = p.ui_button_n;
		o.normal.background.textureScale = { 3, 3 };
		o.normal.background.center = p._scale9_ui_button_n;
		o.normal.background.color = xx::RGBA8_White;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = s.font;
		o.dark = o.normal;
		o.dark.colorplus = 0.5f;
		o.highlight = o.normal;
		o.highlight.background.frame = p.ui_button_h;
		o.highlight.background.center = p._scale9_ui_button_h;
	}

	// link
	{
		auto& o = s.link;
		o.normal.font = s.font;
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
		o.normal.font = s.font;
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
		o.normal.font = s.font;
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
		o.normal.font = s.font;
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
		o.normal.font = s.font;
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
		o.normal.font = s.font;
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
		s.scrollView.highlight.scrollBarColorplus = 1.f;
		s.scrollView.dark = o;
		s.scrollView.dark.scrollBarColorplus = 0.175f;
		s.scrollView.dark.colorplus = 0.5f;
	}

	// init entry scene
	LoadKeymapLayout();
	for (auto& entry : GetKeymapLayout().entries) {
		AttachKeymapConnector(entry);
	}
	if (startInS9BTest) SwitchScene<SceneS9BTest>();
	else if (startInBorderS9Test) SwitchScene<SceneBorderS9Test>();
	else if (startInJoyAnim) SwitchScene<SceneJoyAnim>();
	else if (startInKeymapEditor) SwitchScene<SceneKeymapEditor>();
	else if (startInKeymap) SwitchScene<SceneKeymap>();
	else SwitchScene<SceneMenu>();
}

void Game::Update() {
	if (runSeconds > 0 && time >= runSeconds) {
		running = false;
		return;
	}
	auto escape = static_cast<bool>(keyboard[GLFW_KEY_ESCAPE]);
	auto escapePressed = escape && !escapeWasDown;
	escapeWasDown = escape;
	// The editor consumes Esc itself (close dialog / drop focus / return to keymap).
	if (escapePressed && !dynamic_cast<SceneKeymapEditor*>(scene.pointer)) {
		if (dynamic_cast<SceneMenu*>(scene.pointer)) {
			running = false;
			return;
		}
		SwitchScene<SceneMenu>();
	}

	if (scene) {
		scene->Update();
		scene->Draw();
	}
}

void Game::Stat() {
	auto info = xx::DX11GetOutputInfo();
	CoutN(std::format("t={:.1f}s fps={} drawCall={} drawVerts={} delayUpdates.len={} "
		"request={} active={} vsync={} white={:.0f} nits status={}",
		time, drawFPS, drawCall, drawVerts, delayUpdates.len,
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
	if (auto editor = dynamic_cast<SceneKeymapEditor*>(scene.pointer); editor && editor->dirty) editor->Save();
	delayUpdates.Clear();
	ShaderEnd();
	uiHandler.Reset();
	scene.Reset();
	oldScene.Reset();
}
