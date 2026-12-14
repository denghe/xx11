#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_keymap.h"
#include "scene_keymap_editor.h"
#include "scene_joyanim.h"
#include "scene_border_s9_test.h"
#include "scene_s9b_test.h"
#include "scene_settings.h"
#include "keymap_layout.h"
#include <tp_base_font0_chars.h>

namespace {
	namespace colors {
		using namespace xx::literals;
		constexpr auto background = 0x101824_rgb;
		constexpr auto text = 0xFFFFFF_rgb;
		constexpr auto buttonTint = 0xDEDEDE_rgb;
	}
}

Game gg;

void Game::Init() {
	title = "examples_joypad";
	windowSize = designSize = { 1280, 800 };
	SetDefaultGLClearColor(colors::background);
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

	// init bmfont by tp_base.fonts
	constexpr auto charCount = std::size(tp_base_font0_chars);
	static_assert(std::tuple_size_v<decltype(Tp_base::font0_)> == charCount);
	static_assert(std::tuple_size_v<decltype(Tp_base::font2_)> == charCount);
	xx::Shared<xx::BMFont> font0, font2;
	font0.Emplace()->Init(tp_base.font0_.data(), charCount, tp_base_font0_chars);
	font2.Emplace()->Init(tp_base.font2_.data(), charCount, tp_base_font0_chars);

	auto& p = tp_base;
	xx::S9Cfg button{ p.ui_button_n, 3, p._scale9_ui_button_n};
	xx::S9Cfg panel{ p.ui_panel, 3, p._scale9_ui_panel };
	xx::S9Cfg bar{ p.ui_slider_bar, 3, p._scale9_ui_slider_bar };
	xx::S9Cfg block{ p.ui_slider_block, 3, p._scale9_ui_slider_block };
	uiDefaults.FillSettings<1.f, 3.5f, .5f>(font0, colors::text, button, { 10, 20, 10, 20 },
		panel, bar, block, p.ui_checkbox_[0], p.ui_checkbox_[1], p.ui_dropdownlist_icon, p.ui_dropdownlist_head);

	console->SetDefaults(uiDefaults);
	auto& s = tp_skin1;
	button = xx::S9Cfg{ s.pics_s9wb, 0.5f, s._scale9_pics_s9wb, colors::buttonTint };
	//panel = { p.ui_panel, 3, p._scale9_ui_panel };
	//bar = { p.ui_slider_bar, 3, p._scale9_ui_slider_bar };
	//block = { p.ui_slider_block, 3, p._scale9_ui_slider_block };
	uiDefaults.FillSettings<1.f, 2.f, .5f>(font0, colors::text, button, { 12, 20, 12, 20 },
		panel, bar, block, p.ui_checkbox_[0], p.ui_checkbox_[1], p.ui_dropdownlist_icon, p.ui_dropdownlist_head);

	// init entry scene
	LoadKeymapLayout();
	for (auto& entry : GetKeymapLayout().entries) {
		AttachKeymapConnector(entry);
	}
	if (startInSettings) SwitchScene<SceneSettings>();
	else if (startInS9BTest) SwitchScene<SceneS9BTest>();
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
		if (auto settings = dynamic_cast<SceneSettings*>(scene.pointer); settings && settings->dialog) {
			settings->CloseDialog();
		}
		else SwitchScene<SceneMenu>();
	}

	if (scene) scene->Update();
}

void Game::Draw() {
	if (scene) scene->Draw();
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
