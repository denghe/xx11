#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_snake.h"
#include "scene_snake_cpu.h"
#include "scene_bugs.h"
#include "scene_bugs_gpu.h"
#include <tp_base_font0_chars.h>

Game gg;

void PhysCheckBox::InitRow(int64_t layer, XY pos, XY pivot, XY dimensions, bool checked,
	std::string_view text, xx::LabelButtonDefaults const& style) {
	BeginInit(layer, pos, pivot, dimensions, checked).SetDefaults(gg.uiDefaults.checkBox);
	auto h = size.y - style.paddings.TopBottom();
	assert(h > 0);
	auto& mark = RefCheckMark();
	mark.z = z + 2;
	mark.anchor = { 1, 0 };
	mark.position = { size.x - style.paddings.right, style.paddings.bottom };
	mark.size = h;
	Make<xx::Label>()->Init(z + 1, style.paddings.LeftBottom(), 0, h,
		style.textColor, mark.colorplus, style.font).SetText(text);
	Make<xx::Scale9>()->Init(z, 0, 0, size, style.background, mark.colorplus);
	Commit();
}

void PhysCheckBox::ApplyLayout() {
	xx::CheckBox::ApplyLayout();
	At<xx::Label>(1).txt.colorplus = At<xx::Scale9>(2).s9.colorplus = RefCheckMark().colorplus;
}

void Game::Init() {
	title = "examples_phys";
	windowSize = designSize = { 1280, 800 };
	SetDefaultGLClearColor(0x101824_rgb);
}

void Game::GLInit() {
	SetMinimumWindowSize({640, 400});
	// Depth rejection is the default for the GPU bugs scene: overlapping sprites are
	// only shaded once, which is worth several times the frame rate at high chain counts.
	bugsDepth = true;

	snakeHead = LoadTexture("res/snake_head.png");
	snakeBody = LoadTexture("res/snake_body.png");
	snakeTail = LoadTexture("res/snake_tail.png");

	bugHead = LoadTexture("res/bug_head1.png");
	bugBody = LoadTexture("res/bug_body.png");
	bugTail = LoadTexture("res/bug_tail.png");

	// Pack sprites, UI and fonts before any consumers copy their frames.
	auto&& resRootPath = std::filesystem::current_path() / u8"res";
	tp_base.Load(resRootPath);
	xx::RectPacker rp;
	rp.AddFramePointsToFS(tp_base);
	rp.fs.Emplace(&snakeHead);
	rp.fs.Emplace(&snakeBody);
	rp.fs.Emplace(&snakeTail);
	rp.fs.Emplace(&bugHead);
	rp.fs.Emplace(&bugBody);
	rp.fs.Emplace(&bugTail);
	rp.AutoPack();

	// The bug sprites are drawn centered, like the original example's cAnchor.
	bugHead.anchor = bugBody.anchor = bugTail.anchor = { 0.5f, 0.5f };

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
	xx::S9Cfg button{ p.ui_button_n, 3, p._scale9_ui_button_n};
	xx::S9Cfg panel{ p.ui_panel, 3, p._scale9_ui_panel };
	xx::S9Cfg bar{ p.ui_slider_bar, 3, p._scale9_ui_slider_bar };
	xx::S9Cfg block{ p.ui_slider_block, 3, p._scale9_ui_slider_block };
	uiDefaults.FillSettings<1.f, 3.5f, .5f>(font0, 0xFFFFFF_rgb, button, { 10, 20, 10, 20 },
		panel, bar, block, p.ui_checkbox_[0], p.ui_checkbox_[1], p.ui_dropdownlist_icon, p.ui_dropdownlist_head);

	// Use the same defaults for the application UI.

	// init entry scene
	if (startWithBugsGpu) SwitchScene<SceneBugsGpu>();
	else if (startWithBugs) SwitchScene<SceneBugs>();
	else if (startWithSnakeCpu) SwitchScene<SceneSnakeCpu>();
	else if (startWithSnake) SwitchScene<SceneSnake>();
	else SwitchScene<SceneMenu>();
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
	delayUpdates.Clear();
	ShaderEnd();
	uiHandler.Reset();
	scene.Reset();
	oldScene.Reset();
}
