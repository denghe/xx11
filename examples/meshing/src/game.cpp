#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_meshing.h"
#include <tp_base_font0_chars.h>

Game gg;

void Game::Init() {
	title = "examples_meshing - Voxel Terrain";
	windowSize = designSize = { 1280, 800 };
	SetDefaultGLClearColor({16, 24, 36, 255});
}

void Game::GLInit() {
	SetMinimumWindowSize({640, 400});

	// load texture packer s
	auto&& resRootPath = std::filesystem::current_path() / u8"res";
	tp_base.Load(resRootPath);
	/*
	//tp_res.Load(resRootPath);
	// ... load more tps here

	// combine tex cross tp_xxxx
	xx::RectPacker rp;
	rp.AddFramePointsToFS(tp_base);
	rp.AddFramePointsToFS(tp_res);
	// ...
	rp.AutoPack();
	*/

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

	auto& p = tp_base;
	xx::S9Cfg button{ p.ui_button_n, 3, p._scale9_ui_button_n, xx::RGBA8_White };
	xx::S9Cfg buttonHighlight{ p.ui_button_h, 3, p._scale9_ui_button_h, xx::RGBA8_White };
	xx::S9Cfg panel{ p.ui_panel, 3, p._scale9_ui_panel, xx::RGBA8_White };
	xx::S9Cfg bar{ p.ui_slider_bar, 3, p._scale9_ui_slider_bar, xx::RGBA8_White };
	xx::S9Cfg block{ p.ui_slider_block, 3, p._scale9_ui_slider_block, xx::RGBA8_White };

	// Initialize the system console skin before any application skin.
	defaultConsoleSkin->InitConsole(font0, button, buttonHighlight, panel, bar, block,
		p.ui_checkbox_[0], p.ui_checkbox_[1], p.ui_dropdownlist_icon, p.ui_dropdownlist_head);

	*defaultSkin = *defaultConsoleSkin;

	// init entry scene
	SwitchScene<SceneMeshing>();
}

void Game::Update() {
	if (runSeconds > 0 && time >= runSeconds) {
		running = false;
		return;
	}
	auto escape = bool(keyboard[GLFW_KEY_ESCAPE]);
	if (escape && !escapeDown) {
		if (dynamic_cast<SceneMenu*>(scene.pointer)) {
			running = false;
			return;
		}
		SwitchScene<SceneMenu>();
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
		time, fps, drawCall, drawVerts, delayUpdates.len,
		xx::DX11OutputModeName(info.requested),
		info.hdrActive ? "HDR scRGB" : "SDR", info.vsync ? "on" : "off", info.paperWhiteNits,
		info.status));
	if (auto meshingScene = dynamic_cast<SceneMeshing*>(scene.pointer)) {
		auto const& stats = meshingScene->renderer.Stats();
		CoutN(std::format("meshing auto={} tasks={}/{} pendingChunks={} discardedTotal={} chunks={}/{}",
			meshingScene->autoEditing ? "on" : "off", stats.pendingTaskCount, stats.taskCapacity,
			stats.pendingChunkCount, stats.discardedChunkTotal, stats.drawnChunkCount, stats.chunkCount));
	}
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
