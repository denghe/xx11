#include "pch.h"
#include "scene_ui_window.h"
#include "scene_ui_helpers.h"
#include "scene_menu.h"

namespace {
	constexpr std::array<std::pair<xx::TaskBar::DockEdge, std::string_view>, 4> dockEdges{
		std::pair{ xx::TaskBar::DockEdge::Top, std::string_view{ "Top" } },
		std::pair{ xx::TaskBar::DockEdge::Bottom, std::string_view{ "Bottom" } },
		std::pair{ xx::TaskBar::DockEdge::Left, std::string_view{ "Left" } },
		std::pair{ xx::TaskBar::DockEdge::Right, std::string_view{ "Right" } }
	};
	void SetWindowFrames(xx::Window& window, bool enabled) {
		auto skin = xx::MakeShared<xx::Skin>(*window.skin);
		auto& cfg = skin->window;
		cfg.minimizeFrame = enabled ? gg.tp_base.ui_window_min : xx::Frame{};
		cfg.maximizeFrame = enabled ? gg.tp_base.ui_window_max : xx::Frame{};
		cfg.restoreFrame = enabled ? gg.tp_base.ui_window_restore : xx::Frame{};
		cfg.closeFrame = enabled ? gg.tp_base.ui_window_close : xx::Frame{};
		window.SetSkin(skin);
	}
}

void SceneUIWindow::Demo::Layout() {
	auto w = window.TryGetPointer();
	auto b = body.TryGetPointer();
	auto a = arena.TryGetPointer();
	auto v = viewport.TryGetPointer();
	auto s = stage.TryGetPointer();
	if (!w || !b || !a || !v || !s) return;
	auto available = w->RefContent().size;
	b->position = { 0, available.y };
	v->size = { std::max(260.f, available.x - 40.f), std::max(90.f, available.y - 258.f) };
	auto contentSize = v->size + XY{ 128, 96 };
	v->InitContentSize(contentSize);
	s->position = { 0, contentSize.y };
	a->Init(a->z, a->position, a->anchor, a->frame,
		contentSize, false,
		xx::ImageRadians::Zero, a->color);
	if (scrollHint) scrollHint->position = { 16, -contentSize.y + 30 };
	b->FillTransRecursive();
	Update(0);
}

void SceneUIWindow::Demo::Update(float delta) {
	auto w = window.TryGetPointer();
	if (!w || !w->parent || !w->IsShown() || w->IsMinimized()) return;
	auto a = arena.TryGetPointer();
	auto m = marker.TryGetPointer();
	if (!a || !m) return;
	if (!paused) phase += delta;
	auto x = (std::sin(phase * 1.3f) * .5f + .5f) * std::max(0.f, a->size.x - 38.f);
	auto y = (std::sin(phase * 1.9f) * .5f + .5f) * std::max(0.f, a->size.y - 38.f);
	m->position = a->position + XY{ 19.f + x, -19.f - y };
	m->FillTransRecursive();
}

void SceneUIWindow::Init() {
	using namespace scene_ui;
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Image>()->Init(-10, { -640, 400 }, gg.a7, gg.tp_base.ui_dot, { 1280, 800 }, false,
		xx::ImageRadians::Zero, { 15, 22, 33, 255 });
	auto bar = ui->Make<xx::TaskBar>();
	bar->Init(10000);
	taskBar = bar;
	Text(*ui, { -570, 342 }, "Window / TaskBar", 30, xx::RGBA8_White);
	Text(*ui, { -200, 334 }, "Taskbar edge:", 17);
	float x = -40;
	for (size_t i = 0; i < dockEdges.size(); ++i) {
		auto [edge, name] = dockEdges[i];
		auto button = Action(*ui, { x, 344 }, name, [this, edge] { SetTaskBarDockEdge(edge); });
		button->selected = bar->GetDockEdge() == edge;
		button->FillTransRecursive();
		dockButtons[i] = button;
		x += button->size.x + 12;
	}
	auto limitText = [this] {
		auto limit = ui->GetWindowLimit();
		return limit ? std::format("Window limit: {}", limit) : std::string("Window limit: Off");
	};
	auto limitButton = Action(*ui, { x + 12, 344 }, limitText(), {});
	limitButton->onClicked = [this, button = limitButton.pointer, limitText] {
		ui->SetWindowLimit(ui->GetWindowLimit() ? 0u : xx::Node::defaultWindowLimit);
		button->SetTextFTR(limitText());
	};
	x = -570;
	for (auto const& item : std::initializer_list<std::pair<std::string_view, std::function<void()>>>{
		{ "New window", [this] { AddWindow(); } },
		{ "Standalone", [this] { AddWindow(false, false); } },
		{ "Empty window", [this] { AddEmptyWindow(); } },
		{ "Empty windows", [this] { for (int i=0;i<100;i++) AddEmptyWindow(); } },
		{ "Modal window", [this] { AddWindow(true); } },
		{ "Reset", [this] { ResetWindows(); } },
		{ "Back", [] { gg.SwitchScene<SceneMenu>(); } }
	}) {
		auto button = Action(*ui, { x, 298 }, item.first, item.second);
		x += button->size.x + 12;
	}
	status = Text(*ui, { -570, -306 }, "", 17, accent);
	Text(*ui, { -570, -332 }, "Click Empty windows to add 100. Toggle the limit to show all. Task icons switch, restore or minimize. Esc closes the top window.", 16);
	ResetWindows();
}

void SceneUIWindow::SetTaskBarDockEdge(xx::TaskBar::DockEdge edge) {
	auto bar = taskBar.Lock();
	if (!bar) return;
	bar->SetDockEdge(edge);
	for (size_t i = 0; i < dockEdges.size(); ++i) {
		if (auto button = dockButtons[i].Lock()) {
			button->selected = dockEdges[i].first == edge;
			button->FillTransRecursive();
		}
		if (dockEdges[i].first == edge) SetStatus(std::format("Taskbar edge: {}", dockEdges[i].second));
	}
}

void SceneUIWindow::SetStatus(std::string_view text) {
	if (auto label = status.TryGetPointer()) label->SetText(text);
	gg.CoutN(std::format("Window: {}", text));
}

void SceneUIWindow::AddWindow(bool modal, bool docked) {
	using namespace scene_ui;
	auto id = ++nextId;
	auto w = ui->Make<xx::Window>();
	auto stagger = float((id - 1) % 5);
	w->Init(100 + id * 200, { -550.f + stagger * 210.f, 232.f - stagger * 100.f }, gg.a7,
		{ 620, 430 }, std::format("Test scene {}{}", id, modal ? " / modal" : docked ? "" : " / standalone"));
	if (id % 2 == 0) SetWindowFrames(*w, true);
	if (docked) w->SetTaskBar(taskBar);
	if (id % 3 == 1) w->SetIcon(gg.tp_base.ui_gear);
	else if (id % 3 == 2) w->SetIcon(gg.tp_base.ui_heart);
	auto demo = xx::MakeShared<Demo>();
	demo->window = w;
	demo->phase = id * -.4f;
	demos.Add(demo);
	auto body = w->MakeContent<xx::Node>();
	body->Init(w->RefContent().z + 1);
	demo->body = body;
	auto z = body->z + 1;
	auto text = [&](XY pos, std::string_view value, float size = 17.f, xx::RGBA8 color = muted) {
		auto label = body->Make<xx::Label>();
		label->Init(z + 2, pos, gg.a7, size, color).SetText(value);
		return label;
	};
	auto button = [&](XY pos, std::string_view value, std::function<void()> callback) {
		auto b = body->Make<xx::LabelButton>();
		b->SetSkin(CompactSkin());
		b->Init(z + 10, pos, gg.a7, 18).SetTextFTR(value).onClicked = std::move(callback);
		return b;
	};
	text({ 20, -18 }, std::format("Scene {} / independent state", id), 24, colors[(id - 1) % colors.size()]);
	text({ 20, -54 }, modal ? "Modal input stays inside this window until it closes." : "Try overlapping windows, then click the exposed controls.");
	demo->counter = text({ 20, -84 }, "Button clicks: 0", 18, xx::RGBA8_White);
	button({ 20, -118 }, "Count +1", [demo] {
		++demo->clicks;
		if (demo->counter) demo->counter->SetText(std::format("Button clicks: {}", demo->clicks));
	});
	button({ 168, -118 }, "Reset count", [demo] {
		demo->clicks = 0;
		if (demo->counter) demo->counter->SetText("Button clicks: 0");
	});
	auto pause = body->Make<xx::CheckBox>();
	pause->SetSkin(CompactSkin());
	pause->Init(z + 10, { 338, -118 }, gg.a7, { 232, 42 }, false).SetText("Pause scene");
	pause->onValueChanged = [demo](int32_t value) { demo->paused = value != 0; };
	pause->FillTransRecursive();
	auto toggleSkin = CompactSkin();
	for (auto* state : { &toggleSkin->checkBox.normal, &toggleSkin->checkBox.highlight, &toggleSkin->checkBox.dark })
		state->paddings = { 10, 10, 10, 10 };
	float toggleX = 20;
	for (int32_t i = 0; i < 4; ++i) {
		constexpr std::array<std::string_view, 4> names{ "Min", "Max", "Close", "Frame icons" };
		auto toggle = body->Make<xx::CheckBox>();
		toggle->SetSkin(toggleSkin);
		auto width = i == 3 ? 176.f : 122.f;
		toggle->Init(z + 10, { toggleX, -166 }, gg.a7, { width, 42 }, i < 3 || id % 2 == 0).SetText(names[i]);
		toggle->onValueChanged = [demo, i](int32_t value) {
			if (auto window = demo->window.Lock()) {
				if (i == 3) SetWindowFrames(*window, value != 0);
				else window->SetChromeButtonsVisible(
					i == 0 ? value != 0 : window->RefMinimizeButton().visible,
					i == 1 ? value != 0 : window->RefMaximizeButton().visible,
					i == 2 ? value != 0 : window->RefCloseButton().visible);
			}
		};
		toggle->FillTransRecursive();
		toggleX += width + 8;
	}
	text({ 20, -220 }, "Nested scene view / scroll or drag to explore", 16, accent);
	auto viewport = body->Make<xx::ScrollView>();
	viewport->SetSkin(CompactSkin());
	viewport->Init(z + 4, { 20, -246 }, gg.a7, 1, { 560, 126 }, { 688, 222 });
	viewport->SetHorizontalScrollBarEnabled(true, 12);
	viewport->SetVerticalScrollBarEnabled(true, 12);
	demo->viewport = viewport;
	auto stage = viewport->MakeContent<xx::Node>();
	stage->Init(z + 5, { 0, 256 });
	demo->stage = stage;
	auto arena = stage->Make<xx::Image>();
	arena->Init(z + 5, 0, gg.a7, gg.tp_base.ui_dot, { 688, 256 }, false,
		xx::ImageRadians::Zero, { 20, 31, 46, 255 });
	demo->arena = arena;
	auto marker = stage->Make<xx::Image>();
	marker->Init(z + 6, { 40, -40 }, gg.a5, gg.tp_base.ui_dot, { 28, 28 }, false,
		xx::ImageRadians::Zero, colors[(id - 1) % colors.size()]);
	demo->marker = marker;
	stage->Make<xx::Label>()->Init(z + 7, { 16, -14 }, gg.a7, 16, muted)
		.SetText("A larger scene inside a clipped, scrollable viewport");
	auto scrollHint = stage->Make<xx::Label>();
	scrollHint->Init(z + 7, { 16, -226 }, gg.a7, 16, accent)
		.SetText("Bottom of the scene / both scroll bars stay inside the window");
	demo->scrollHint = scrollHint;
	w->onResized = [demo] { demo->Layout(); };
	w->onClosed = [this, id] { SetStatus(std::format("Closed scene {}", id)); };
	w->FillTransRecursive();
	demo->Layout();
	w->BringToFront();
	if (modal) {
		w->Maximize();
		w->SetModal(true);
	}
	SetStatus(std::format("Opened scene {}{}", id, modal ? " as modal" : docked ? " / attached to TaskBar" : " / standalone"));
}

void SceneUIWindow::AddEmptyWindow() {
	auto id = ++nextId;
	auto window = ui->Make<xx::Window>();
	window->Init(100 + id * 200, { rnd.Next(-500.f, 140.f), rnd.Next(-110.f, 210.f) }, gg.a7,
		{ 360, 1 }, std::format("Empty {} / {}", id, rnd.NextWord(10)));
	window->SetTaskBar(taskBar);
	window->onClosed = [this, id] { SetStatus(std::format("Closed empty window {}", id)); };
	window->RefContent().SetScissorEnabled(false);	// for test draw call optimize
	auto demo = xx::MakeShared<Demo>();
	demo->window = window;
	demos.Add(demo);
	window->BringToFront();
	SetStatus(std::format("Opened {} / content height {:.0f}px", window->GetTitle(), window->RefContent().size.y));
}

void SceneUIWindow::ResetWindows() {
	for (auto const& demo : demos) {
		if (auto w = demo->window.TryGetPointer(); w && w->parent) w->Close();
	}
	demos.Clear();
	nextId = 0;
	AddWindow();
	AddWindow();
	SetStatus("Two overlapping test scenes are attached to the taskbar.");
}

void SceneUIWindow::Update() {
	auto delta = std::min(gg.delta, .1f);
	for (auto const& demo : demos) demo->Update(delta);
	for (int32_t i = demos.len - 1; i >= 0; --i) {
		auto w = demos[i]->window.TryGetPointer();
		if (!w || !w->parent) demos.RemoveAt(i);
	}
}

void SceneUIWindow::Draw() {
	gg.DrawNode(ui);
}

void SceneUIWindow::OnResize(bool) {
	if (!ui) return;
	ui->Resize(gg.scale);
	if (taskBar) taskBar->RefreshLayout();
	for (auto const& demo : demos) {
		if (auto w = demo->window.TryGetPointer(); w && w->parent) w->RefreshLayout();
	}
}

bool SceneUIWindow::HandleESC() {
	if (auto handler = ui->FindTopESCHandler()) {
		handler->HandleESC();
		return true;
	}
	return false;
}
