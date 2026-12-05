#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_hdr.h"
#include <tp_base_font0_chars.h>

Game gg;

void Game::Init() {
	DisableIME();
	title = "examples_window";
	windowSize = designSize = { 1280, 800 };
}

void Game::GLInit() {
	// load res
	auto&& resRootPath = std::filesystem::current_path() / u8"res";
	tp_base.Load(resRootPath);
	// ...
	// todo: combine tex cross tp_xxxx

	// init bmfont by tp_base.fonts
	constexpr auto charCount = std::size(tp_base_font0_chars);
	assert(tp_base.font0_.size() == charCount);
	font0 = xx::MakeShared<xx::BMFont>();
	font0->Init(tp_base.font0_.data(), charCount, tp_base_font0_chars);
	font2 = xx::MakeShared<xx::BMFont>();
	font2->Init(tp_base.font2_.data(), charCount, tp_base_font0_chars);

	// replace default font
	gg.embed.font_sys = font0;

	// init entry scene
	if (startWithHDR) SwitchScene<SceneHDR>();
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
