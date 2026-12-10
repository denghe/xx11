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
	auto& p = tp_skin1;

	// default font
	constexpr auto charCount = std::size(tp_base_font0_chars);
	static_assert(std::tuple_size_v<decltype(Tp_base::font0_)> == charCount);
	s.font.Emplace()->Init(tp_base.font0_.data(), charCount, tp_base_font0_chars);

	// The skin atlas supplies backgrounds and borders; fonts and icons stay in tp_base.
	auto background = [](xx::Frame const& frame, xx::FromTo<XY> center, xx::Frame const& border) {
		xx::S9Cfg cfg;
		cfg.frame = frame;
		cfg.center = center;
		// These frames have 15px corners and 26px outer padding.
		cfg.textureScale = .25f;
		cfg.color = { 31, 48, 65, 255 };
		cfg.borderFrame = border;
		cfg.borderColor = { 58, 91, 106, 255 };
		return cfg;
	};
	auto commonBackground = background(p.pics_common_bg, p._scale9_pics_common_bg, p.pics_common_bg_border);
	auto tabBackground = background(p.pics_tab_bg, p._scale9_pics_tab_bg, p.pics_tab_bg_border);
	auto interactionStates = [](auto& states) {
		states.dark = states.normal;
		states.dark.colorplus = .5f;
		states.highlight = states.normal;
		states.highlight.background.color = { 49, 76, 90, 255 };
		states.highlight.background.borderColor = { 102, 191, 174, 255 };
	};

	// labelButton
	{
		auto& o = s.labelButton;
		o.normal.background = tabBackground;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = s.font;
		interactionStates(o);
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
		auto& o = s.textInput;
		o.normal.background = commonBackground;
		o.normal.paddings = s.labelButton.normal.paddings;
		o.normal.font = s.font;
		interactionStates(o);
	}

	// colorPicker
	{
		auto& o = s.colorPicker;
		o.normal.background = commonBackground;
		o.normal.font = s.font;
		interactionStates(o);
	}

	// imageButton
	{
		auto& o = s.imageButton;
		o.normal.background = tabBackground;
		interactionStates(o);
	}

	// imageLabelButton
	{
		auto& o = s.imageLabelButton;
		o.normal.background = tabBackground;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = s.font;
		interactionStates(o);
	}

	// checkBox
	{
		auto& o = s.checkBox;
		o.normal.background = tabBackground;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = s.font;
		o.normal.icon0 = tp_base.ui_checkbox_[0];
		o.normal.icon1 = tp_base.ui_checkbox_[1];
		interactionStates(o);
	}

	// dropDownList
	{
		auto& o = s.dropDownList;
		o.normal.background = tabBackground;
		o.normal.popup = commonBackground;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = s.font;
		o.normal.icon = tp_base.ui_dropdownlist_icon;
		interactionStates(o);
	}

	// dropDownListItem
	{
		auto& o = s.dropDownListItem;
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = s.font;
		o.normal.icon = tp_base.ui_dropdownlist_head;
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
		o.normal.background = tabBackground;
		o.normal.bar = commonBackground;
		o.normal.bar.color = { 77, 152, 141, 255 };
		o.normal.block = commonBackground;
		o.normal.block.color = { 170, 211, 204, 255 };
		o.normal.paddings = { 20, 40, 20, 40 };
		o.normal.font = s.font;
		interactionStates(o);
	}

	// scrollView
	{
		auto& o = s.scrollView.normal;
		o.background = commonBackground;
		o.backgroundPaddings = { 4, 4, 4, 4 };
		o.scrollBarWidth = 16.f;
		o.scrollBarHeight = 16.f;
		o.scrollBarHorizontalAlpha = 1.f;
		o.scrollBarVerticalAlpha = 1.f;
		o.scrollBarTrack = commonBackground;
		o.scrollBarThumb = s.slider.normal.block;
		o.scrollBarColorplus = 0.35f;
		s.scrollView.highlight = o;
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
