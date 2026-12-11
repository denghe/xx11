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

	// Initialize the system console skin before the app skin.
	auto& cs = *defaultConsoleSkin;
	constexpr auto charCount = std::size(tp_base_font0_chars);
	static_assert(std::tuple_size_v<decltype(Tp_base::font0_)> == charCount);
	cs.font.Emplace()->Init(tp_base.font0_.data(), charCount, tp_base_font0_chars);
	auto& base = tp_base;
	xx::S9Cfg button{ base.ui_button_n, 3, base._scale9_ui_button_n, xx::RGBA8_White };
	xx::S9Cfg buttonHighlight{ base.ui_button_h, 3, base._scale9_ui_button_h, xx::RGBA8_White };
	xx::S9Cfg panel{ base.ui_panel, 3, base._scale9_ui_panel, xx::RGBA8_White };
	xx::S9Cfg bar{ base.ui_slider_bar, 3, base._scale9_ui_slider_bar, xx::RGBA8_White };
	xx::S9Cfg block{ base.ui_slider_block, 3, base._scale9_ui_slider_block, xx::RGBA8_White };
	cs.InitConsole(cs.font, button, buttonHighlight, panel, bar, block,
		base.ui_checkbox_[0], base.ui_checkbox_[1], base.ui_dropdownlist_icon, base.ui_dropdownlist_head);

	// Copy console defaults, then apply the tp_skin1 appearance.
	auto& s = *defaultSkin;
	s = cs;
	auto& p = tp_skin1;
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
	auto highlighted = [](xx::S9Cfg cfg) {
		cfg.color = { 49, 76, 90, 255 };
		cfg.borderColor = { 102, 191, 174, 255 };
		return cfg;
	};
	auto setBackground = [&](auto& states, xx::S9Cfg const& cfg) {
		states.normal.background = states.dark.background = cfg;
		states.highlight.background = highlighted(cfg);
	};
	setBackground(s.labelButton, tabBackground);
	setBackground(s.imageButton, tabBackground);
	setBackground(s.imageLabelButton, tabBackground);
	setBackground(s.checkBox, tabBackground);
	setBackground(s.dropDownList, tabBackground);
	setBackground(s.slider, tabBackground);
	setBackground(s.textInput, commonBackground);
	setBackground(s.colorPicker, commonBackground);
	s.colorPicker.normal.paddings = s.colorPicker.highlight.paddings = s.colorPicker.dark.paddings = { 12, 12, 12, 12 };
	s.dropDownList.normal.popup = s.dropDownList.highlight.popup = s.dropDownList.dark.popup = commonBackground;
	for (auto* o : { &s.slider.normal, &s.slider.highlight, &s.slider.dark }) {
		o->bar = commonBackground;
		o->bar.color = { 77, 152, 141, 255 };
		o->block = commonBackground;
		o->block.color = { 170, 211, 204, 255 };
	}
	for (auto* o : { &s.scrollView.normal, &s.scrollView.highlight, &s.scrollView.dark }) {
		o->background = commonBackground;
		o->scrollBarTrack = commonBackground;
		o->scrollBarThumb = s.slider.normal.block;
	}
	s.scrollView.highlight.colorplus = 1.f;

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
