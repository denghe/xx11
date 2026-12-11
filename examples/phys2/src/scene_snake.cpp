#include "pch.h"
#include "game.h"
#include "scene_snake.h"
#include <charconv>

namespace {
	constexpr float kInset{ .82f };	// socket / plug sit this far out; neighbours overlap a little
	constexpr int32_t kPathSamples{ 720 };
	constexpr xx::XY pathCenter{ 165.f, 0.f };
	constexpr float pathA{ 400.f };		// lemniscate of Bernoulli: x = a cos t / (1 + sin^2 t)
	constexpr float pathYScale{ 1.15f };	// y = yScale * a sin t cos t / (1 + sin^2 t)
	constexpr float bodyHeight{ 52.f };	// world height of a body part at scale 1
	constexpr float kMinSpeed{ 60.f }, kMaxSpeed{ 800.f };
	constexpr float kMinScale{ 0.4f }, kMaxScale{ 2.f };

	// The engine blends with (ONE, ONE_MINUS_SRC_ALPHA), so a tint is expected to be
	// premultiplied. The disc texture is premultiplied white, hence rgb * a here.
	constexpr xx::RGBA8 colorPath{ 27, 37, 51, 110 };
	constexpr xx::RGBA8 colorSocket{ 60, 121, 207, 220 };
	constexpr xx::RGBA8 colorPlug{ 226, 85, 85, 240 };
	constexpr xx::RGBA8 colorAccent{ 120, 210, 255, 255 };
	constexpr xx::RGBA8 colorMuted{ 152, 170, 192, 255 };
	constexpr xx::RGBA8 colorWhite{ 255, 255, 255, 255 };

	constexpr float kDeg2Rad{ std::numbers::pi_v<float> / 180.f };
	constexpr float kRad2Deg{ 180.f / std::numbers::pi_v<float> };

	xx::XY Dir(float radians_) { return { std::cos(radians_), std::sin(radians_) }; }

	// -> (-180, 180]
	float NormDeg(float d_) {
		d_ = std::fmod(d_, 360.f);
		if (d_ > 180.f) d_ -= 360.f;
		else if (d_ <= -180.f) d_ += 360.f;
		return d_;
	}

	bool ParseInt(std::string const& s_, int32_t& out_) {
		auto b = s_.data();
		auto e = b + s_.size();
		while (b != e && (*b == ' ' || *b == '\t')) ++b;
		while (e != b && (e[-1] == ' ' || e[-1] == '\t')) --e;
		if (b == e) return false;
		int32_t v{};
		auto [p, ec] = std::from_chars(b, e, v);
		if (ec != std::errc{} || p != e) return false;
		out_ = v;
		return true;
	}
}

void SceneSnake::Init() {
	gg.SetUIKeyboardHandler({});

	BuildPath();
	pathS = 0;
	Rebuild();

	ui.Emplace()->InitRoot(gg.scale);
	// side panel (the play area just keeps the clear color, so the snake stays on top of nothing)
	ui->Make<xx::Image>()->Init(0, { -640, 400 }, gg.a7, gg.tp_base.ui_dot, { 360, 800 }, false,
		xx::ImageRadians::Zero, { 22, 30, 43, 235 });
	ui->Make<xx::Image>()->Init(1, { -640, 400 }, gg.a7, gg.tp_base.ui_dot, { 4, 800 }, false,
		xx::ImageRadians::Zero, colorAccent);

	ui->Make<xx::Label>()->Init(2, { -620, 348 }, gg.a7, 30, colorWhite).SetText("SNAKE");
	ui->Make<xx::Label>()->Init(2, { -620, 314 }, gg.a7, 15, colorMuted)
		.SetText("lemniscate path / plug into socket");

	speedSlider = ui->Make<xx::Slider>();
	speedSlider->callbackWhenBlockMoving = true;
	speedSlider->valueToString = [](double v) { return std::format("{:.0f} px/s", kMinSpeed + v * (kMaxSpeed - kMinSpeed)); };
	speedSlider->Init(3, { -620, 258 }, gg.a7, 44, 126, 104, 90, (speed - kMinSpeed) / (kMaxSpeed - kMinSpeed))("Speed");
	speedSlider->onChanged = [this](double v) { speed = kMinSpeed + float(v) * (kMaxSpeed - kMinSpeed); };

	scaleSlider = ui->Make<xx::Slider>();
	scaleSlider->callbackWhenBlockMoving = true;
	scaleSlider->valueToString = [](double v) { return std::format("{:.2f}x", kMinScale + v * (kMaxScale - kMinScale)); };
	scaleSlider->Init(3, { -620, 204 }, gg.a7, 44, 126, 104, 90, (userScale - kMinScale) / (kMaxScale - kMinScale))("Scale");
	scaleSlider->onChanged = [this](double v) {
		userScale = kMinScale + float(v) * (kMaxScale - kMinScale);
		Rebuild();
	};

	partsSlider = ui->Make<xx::Slider>();
	partsSlider->callbackWhenBlockMoving = true;
	partsSlider->valueToString = [](double v) { return std::format("{:.0f}", std::round(v * 100)); };
	partsSlider->Init(3, { -620, 150 }, gg.a7, 44, 126, 104, 90, bodyCount / 100.0)("Segments");
	partsSlider->onChanged = [this](double v) {
		auto n = int32_t(std::round(v * 100));
		if (n == bodyCount) return;
		bodyCount = n;
		Rebuild();
	};

	ui->Make<xx::Label>()->Init(2, { -620, 100 }, gg.a7, 16, colorWhite).SetText("Joint angle range");
	ui->Make<xx::Label>()->Init(2, { -620, 74 }, gg.a7, 16, colorMuted).SetText("min");
	ui->Make<xx::Label>()->Init(2, { -494, 74 }, gg.a7, 16, colorMuted).SetText("max");

	angleMinInput = ui->Make<xx::TextInput>();
	angleMinInput->Init(3, { -620, 22 }, gg.a7, { 118, 46 }, 22);
	angleMinInput->SetText("150").SetPlaceholder("150");

	angleMaxInput = ui->Make<xx::TextInput>();
	angleMaxInput->Init(3, { -494, 22 }, gg.a7, { 118, 46 }, 22);
	angleMaxInput->SetText("210").SetPlaceholder("210");

	// typing no longer applies live: the range only takes effect when confirmed
	angleApplyButton = ui->Make<xx::LabelButton>();
	angleApplyButton->Init(2, { -368, 22 }, gg.a7, 0, { 88, 46 });
	angleApplyButton->SetTextFTR("OK").onClicked = [this] { ApplyAngleInputs(); };

	ui->Make<xx::Label>()->Init(2, { -620, -24 }, gg.a7, 15, colorMuted)
		.SetText("The child part may only sit within");
	ui->Make<xx::Label>()->Init(2, { -620, -50 }, gg.a7, 15, colorMuted)
		.SetText("this angle range behind its socket.");
	ui->Make<xx::Label>()->Init(2, { -620, -76 }, gg.a7, 15, colorMuted)
		.SetText("blue: socket   red: plug");
	ui->Make<xx::Label>()->Init(2, { -620, -296 }, gg.a7, 15, colorMuted)
		.SetText("right drag: pan   wheel: zoom");
	ui->Make<xx::Label>()->Init(2, { -620, -326 }, gg.a7, 15, colorMuted)
		.SetText("Esc: menu   D: dots   R: reset view");
	ui->FillTransRecursive();
}

void SceneSnake::BuildPath() {
	// Sample first, then take tangents from the neighbours so any closed curve works.
	auto const n = kPathSamples;
	std::vector<xx::XY> pts(n);
	for (int32_t i = 0; i < n; ++i) {
		auto t = 2.f * std::numbers::pi_v<float> * float(i) / float(n);
		auto s = std::sin(t);
		auto c = std::cos(t);
		auto d = 1.f + s * s;
		pts[i] = xx::XY{ pathA * c / d, pathYScale * pathA * s * c / d };
	}

	path.clear();
	path.reserve(n + 1);
	auto total{ 0.f };
	xx::XY prev{};
	for (int32_t i = 0; i <= n; ++i) {
		auto const& p = pts[i % n];
		auto const& a = pts[(i + n - 1) % n];
		auto const& b = pts[(i + 1) % n];
		PathPoint pp;
		pp.pos = pathCenter + p;
		pp.angle = std::atan2(b.y - a.y, b.x - a.x);
		if (i) total += std::hypot(p.x - prev.x, p.y - prev.y);
		pp.s = total;
		path.push_back(pp);
		prev = p;
	}
	pathTotal = total;
}

void SceneSnake::PathAt(float s_, xx::XY& pos_, float& angle_) const {
	if (path.size() < 2 || pathTotal <= 0) {
		pos_ = pathCenter;
		angle_ = 0;
		return;
	}
	s_ = std::fmod(s_, pathTotal);
	if (s_ < 0) s_ += pathTotal;
	// find the first point with s >= s_
	size_t lo{}, hi = path.size() - 1;
	while (lo < hi) {
		auto mid = (lo + hi) / 2;
		if (path[mid].s < s_) lo = mid + 1;
		else hi = mid;
	}
	auto const& b = path[lo];
	auto const& a = path[lo ? lo - 1 : path.size() - 1];
	auto span = b.s - a.s;
	auto w = span > 0 ? (s_ - a.s) / span : 0.f;
	pos_ = a.pos + (b.pos - a.pos) * w;
	angle_ = b.angle;
}

xx::Frame* SceneSnake::FrameOf(int32_t kind_) {
	switch (kind_) {
	case 0: return &gg.snakeHead;
	case 1: return &gg.snakeBody;
	default: return &gg.snakeTail;
	}
}

void SceneSnake::Rebuild() {
	auto bodyH = float(gg.snakeBody.uvRect.h);
	drawScale = bodyHeight * userScale / (bodyH > 0 ? bodyH : 200.f);

	auto halfW = [this](int32_t kind_) {
		auto f = FrameOf(kind_);
		return float(f->uvRect.w) * drawScale * .5f;
	};

	auto count = 1 + std::max(0, bodyCount) + 1;
	segs.resize(count);
	segs[0].kind = 0;
	for (int32_t i = 1; i < count - 1; ++i) segs[i].kind = 1;
	segs[count - 1].kind = 2;

	// Chain pitch: each part pulls back by its own and its neighbour's half width.
	auto lag{ 0.f };
	for (size_t i = 0; i < segs.size(); ++i) {
		segs[i].halfW = halfW(segs[i].kind);
		if (i) lag += (segs[i - 1].halfW + segs[i].halfW) * kInset;
		segs[i].lag = lag;
		PathAt(pathS - lag, segs[i].pos, segs[i].angle);
	}
	segmentCount = int32_t(segs.size());
}

void SceneSnake::ApplyAngleInputs() {
	int32_t lo{}, hi{};
	if (!ParseInt(angleMinInput->GetText(), lo) || !ParseInt(angleMaxInput->GetText(), hi)) {
		SyncAngleInputs();
		return;
	}
	lo = std::clamp(lo, -720, 720);
	hi = std::clamp(hi, -720, 720);
	if (hi - lo < 2 || hi - lo > 359) {		// degenerate or wrapped range: keep the old one
		SyncAngleInputs();
		return;
	}
	angleMin = float(lo);
	angleMax = float(hi);
	SyncAngleInputs();
}

void SceneSnake::SyncAngleInputs() {
	angleMinInput->SetText(std::format("{:.0f}", angleMin));
	angleMaxInput->SetText(std::format("{:.0f}", angleMax));
}

float SceneSnake::ViewScale() const { return camZoom * gg.scale; }

void SceneSnake::ResetCamera() {
	camPos = {};
	camZoom = 1.f;
	camVel = {};
	camDragging = false;
	camWheel = {};
}

void SceneSnake::OnMouseWheel(double xoffset, double yoffset) {
	camWheel += yoffset;
}

void SceneSnake::UpdateCamera(float delta_) {
	auto& mouse = gg.mousePos;
	auto rightDown = bool(gg.mouse[GLFW_MOUSE_BUTTON_RIGHT]);
	// the panel owns the left edge of the screen; never start a pan inside it
	auto startable = mouse.x > -280.f;

	// wheel zoom, anchored on the cursor so the point under it stays put
	if (camWheel != 0.0) {
		auto const z = ViewScale();
		auto const before = camPos + mouse / z;
		camZoom = std::clamp(camZoom * std::pow(1.12f, float(camWheel)), .25f, 5.f);
		auto const after = camPos + mouse / ViewScale();
		camPos += before - after;
		camWheel = 0.0;
	}

	if (rightDown) {
		if (!camDragging) {
			if (!startable) return;
			camDragging = true;
			camVel = {};
			camDragLast = mouse;
			return;
		}
		auto const move = mouse - camDragLast;
		camDragLast = mouse;
		camPos -= move / ViewScale();
		// smoothed release velocity, so a flick keeps gliding
		auto const k = std::min(1.f, delta_ / .08f);
		camVel = camVel * (1.f - k) + (-move / ViewScale() / delta_) * k;
		return;
	}

	if (camDragging) {
		camDragging = false;
		auto const speed = std::hypot(camVel.x, camVel.y);
		if (!std::isfinite(speed) || speed < 5.f) camVel = {};
		else if (speed > 6000.f) camVel = camVel * (6000.f / speed);
	}

	// inertia, same exponential decay as ScrollView
	if (camVel.x || camVel.y) {
		camPos += camVel * delta_;
		camVel = camVel * std::exp(-4.f * delta_);
		if (std::hypot(camVel.x, camVel.y) < 5.f) camVel = {};
	}
}

void SceneSnake::Update() {
	auto d = float(std::min(gg.delta, 0.05f));
	if (d <= 0) return;

	auto dDown = bool(gg.keyboard[GLFW_KEY_D]);
	if (dDown && !dotsDown) showDots = !showDots;
	dotsDown = dDown;

	auto rDown = bool(gg.keyboard[GLFW_KEY_R]);
	if (rDown && !resetDown) ResetCamera();
	resetDown = rDown;

	UpdateCamera(d);

	pathS += speed * d;
	PathAt(pathS, segs[0].pos, segs[0].angle);

	maxBend = {};
	maxGap = {};
	auto const relMin = angleMin - 180.f, relMax = angleMax - 180.f;
	for (size_t i = 1; i < segs.size(); ++i) {
		auto& parent = segs[i - 1];
		auto& child = segs[i];

		// Where the path wants this part to point; the socket clamps how far it may turn.
		xx::XY targetPos;
		float targetAngle;
		PathAt(pathS - child.lag, targetPos, targetAngle);
		auto rel = std::clamp(NormDeg((targetAngle - parent.angle) * kRad2Deg), relMin, relMax);
		maxBend = std::max(maxBend, std::abs(rel));
		child.angle = parent.angle + rel * kDeg2Rad;

		// Plug the child into the parent's socket at the fixed chain pitch.
		auto socket = parent.pos + Dir(parent.angle) * (-parent.halfW * kInset);
		child.pos = socket + Dir(child.angle + std::numbers::pi_v<float>) * (child.halfW * kInset);

		auto plug = child.pos + Dir(child.angle) * (child.halfW * kInset);
		maxGap = std::max(maxGap, std::hypot(plug.x - socket.x, plug.y - socket.y));
	}
}

void SceneSnake::Draw() {
	auto s = ViewScale();
	auto proj = [this, s](xx::XY p_) { return (p_ - camPos) * s; };
	auto dotScale = s * 2.f / float(Game::snakeDotTexSize);	// 1 world unit of radius -> this scale
	auto& quad = gg.Quad();

	// path hint dots
	if (!path.empty()) {
		for (size_t i = 0; i < path.size(); i += 12) {
			quad.DrawFrame(gg.snakeDot, proj(path[i].pos), 2.f * dotScale, 0, 1.f, colorPath);
		}
	}

	// parts, tail first so the head covers its own neck
	for (int32_t i = int32_t(segs.size()) - 1; i >= 0; --i) {
		auto& g = segs[i];
		auto f = FrameOf(g.kind);
		if (!f->tex) continue;
		quad.DrawFrame(*f, proj(g.pos), drawScale * s, g.angle, 1.f, colorWhite);
	}

	// joint markers: blue socket, red plug sitting on it
	if (showDots) {
		for (size_t i = 1; i < segs.size(); ++i) {
			auto& parent = segs[i - 1];
			auto& child = segs[i];
			auto socket = parent.pos + Dir(parent.angle) * (-parent.halfW * kInset);
			quad.DrawFrame(gg.snakeDot, proj(socket), 7.f * userScale * dotScale, 0, 1.f, colorSocket);
			auto plug = child.pos + Dir(child.angle) * (child.halfW * kInset);
			quad.DrawFrame(gg.snakeDot, proj(plug), 3.5f * userScale * dotScale, 0, 1.f, colorPlug);
		}
	}

	gg.DrawNode(ui);
}

void SceneSnake::OnResize(bool modeChanged_) {
	if (ui) ui->Resize(gg.scale);
}


