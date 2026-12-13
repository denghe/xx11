#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_snake.h"
#include <tp_base_font0_chars.h>

namespace {
	// White premultiplied disc with a 1px soft edge. Tinted per draw, so the same
	// frame serves the path hint dots and the socket / plug markers.
	xx::Shared<xx::GLTexture> MakeDiscTexture(int32_t size_) {
		auto const c = (size_ - 1) * .5f;
		auto const r = c - 1.f;
		std::vector<xx::RGBA8> pixels(size_t(size_) * size_t(size_));
		for (int32_t y = 0; y < size_; ++y) {
			for (int32_t x = 0; x < size_; ++x) {
				auto const d = std::hypot(float(x) - c, float(y) - c);
				auto const a = std::clamp(r - d + .5f, 0.f, 1.f);
				auto const v = uint8_t(std::lround(a * 255.f));
				pixels[size_t(y) * size_t(size_) + size_t(x)] = xx::RGBA8{ v, v, v, v };
			}
		}
		xx::Shared<xx::GLTexture> t;
		*t.Emplace() = xx::LoadGLTexture(pixels.data(), size_, size_, xx::GL_RGBA);
		return t;
	}
}

Game gg;

void Game::Init() {
	title = "examples_phys2";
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

	// Snake sprites: three parts plus one white disc, packed into a single atlas.
	// One texture means every part, path dot and joint marker goes out as one batch.
	snakeHead = xx::Frame(LoadTexture("res/snake_head.png"));
	snakeBody = xx::Frame(LoadTexture("res/snake_body.png"));
	snakeTail = xx::Frame(LoadTexture("res/snake_tail.png"));
	snakeDot = xx::Frame(MakeDiscTexture(snakeDotTexSize));
	{
		xx::RectPacker sp;
		sp.fs.Emplace(&snakeHead);
		sp.fs.Emplace(&snakeBody);
		sp.fs.Emplace(&snakeTail);
		sp.fs.Emplace(&snakeDot);
		sp.AutoPack();
	}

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
	defaultConsoleSkin->FillSettings<1.f, 3.5f, .5f>(font0, xx::RGBA8_White, button, { 10, 20, 10, 20 },
		panel, bar, block, p.ui_checkbox_[0], p.ui_checkbox_[1], p.ui_dropdownlist_icon, p.ui_dropdownlist_head);

	// Copy console defaults, then apply the tp_skin1 appearance.
	*defaultSkin = *defaultConsoleSkin;

	// init entry scene
	SwitchScene<SceneSnake>();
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
		time, fps, drawCall, drawVerts, delayUpdates.len,
		xx::DX11OutputModeName(info.requested),
		info.hdrActive ? "HDR scRGB" : "SDR", info.vsync ? "on" : "off", info.paperWhiteNits,
		info.status));
	if (auto snake = dynamic_cast<SceneSnake*>(scene.pointer)) {
		CoutN(std::format("snake segments={} maxBend={:.1f}deg maxPlugError={:.4f}",
			snake->segmentCount, snake->maxBend, snake->maxGap));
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