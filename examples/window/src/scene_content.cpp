#include "pch.h"
#include "game.h"
#include "scene_content.h"
#include "scene_menu.h"

SceneContent::~SceneContent() {
	if (gg.sound.soloud && gg.sound.bgm.w.TryGetPointer() == gg.wavs.bgm1.pointer) {
		gg.sound.StopBGM();
	}
}

void SceneContent::Init() {
	cam.Init(gg.scale, 1.f, {});
	heart.Emplace()->Init(gg.tp_res.pics_heart, gg.wavs.heart_jump);

	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, gg.p5 + XY{ 0, -69 }, gg.a5, 48).SetText("hi");
	ui->Make<xx::LabelButton>()->Init(2, gg.p5 + XY{ 0, 60 }, gg.a5, 48).SetTextFTR("change color!!!").onClicked = [this] {
		heart->ChangeColor();
	};
	ui->Make<xx::LabelButton>()->Init(3, gg.p5, gg.a5, 48).SetTextFTR("change anim").onClicked = [this] {
		heart->ChangeAnim();
	};
	ui->Make<xx::LabelButton>()->Init(4, gg.p5 + XY{ 0, -60 }, gg.a5, 48).SetTextFTR("change bg").onClicked = [this] {
		bgChanged = !bgChanged;
		if (bgChanged) {
			GenTiledBG();
		}
	};
	fpsLabel = ui->Make<xx::Label>();
	fpsLabel->Init(10, gg.p7 + XY{ 16, -16 }, gg.a7, 22).SetText("fps = ");
	backButton = ui->Make<xx::LabelButton>();
	backButton->Init(10, gg.p9 + XY{ -16, -16 }, gg.a9, 24).SetTextFTR("Back to menu").onClicked = [] {
		gg.SwitchScene<SceneMenu>();
	};

	GenTiledBG();
	gg.PlayMusic(gg.wavs.bgm1, 0.5f);
}

void SceneContent::Update() {
	if (lastFPS != gg.fps) {
		lastFPS = gg.fps;
		fpsLabel->SetText(std::format("fps = {}", lastFPS));
	}
	if (gg.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP](0.01f)
		|| gg.keyboard[GLFW_KEY_Z](0.01f)
		|| gg.joy.btns[GLFW_GAMEPAD_BUTTON_A](0.01f)) {
		cam.SetLogicScale(cam.logicScale + 0.001f);
	}
	if (gg.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN](0.01f)
		|| gg.keyboard[GLFW_KEY_X](0.01f)
		|| gg.joy.btns[GLFW_GAMEPAD_BUTTON_B](0.01f)) {
		cam.SetLogicScale(cam.logicScale - 0.001f);
	}
	heart->Update();
	if (!bgChanged) {
		bgOffset += XY{ 0.5f, 0.5f } * gg.delta;
	}
}

void SceneContent::Draw() {
	if (bgChanged) {
		gg.Tiled().Alloc(gg.pics.tiled9.tex, tiledData)->Fill(0, tiledBGScale * cam.scale, 32.f);
	}
	else {
		gg.QuadEx().DrawFrame(gg.tp_res.pics_heart
			, { 0.f, 0.f }
			, gg.designSize.x / gg.tp_res.pics_heart.uvRect.w * cam.scale
			, 100
			, bgOffset
			, 0.f
			, 0.5f
		);
	}
	heart->Draw(cam);
	gg.DrawNode(ui);
}

void SceneContent::OnResize(bool modeChanged_) {
	if (ui) {
		ui->Resize(gg.scale);
		fpsLabel->Resize(gg.p7 + XY{ 16, -16 }, 1);
		backButton->Resize(gg.p9 + XY{ -16, -16 }, 1);
	}
	cam.SetBaseScale(gg.scale);
}

void SceneContent::GenTiledBG() {
#if 1
	XYi gridSize{ 1024, 1024 };
	XYi tiledTexSize{ (gridSize.x + 7) & ~7u, (gridSize.y + 7) & ~7u };
	tiledBGScale = gg.designSize.y / (float)gridSize.y / 32;
	gg.CoutN(std::format("gridSize: {} x {}", gridSize.x, gridSize.y));
	gg.CoutN(std::format("tiledBGScale: {}", tiledBGScale));
	auto secs = xx::NowEpochSeconds();
	auto d = std::make_unique<std::array<uint8_t, 2>[]>(tiledTexSize.x * tiledTexSize.y);
	for (int y = 0; y < gridSize.y; ++y) {
		for (int x = 0; x < gridSize.x; ++x) {
			auto idx = (uint8_t)rnd.Next<int32_t>(0, 9);
			auto color = (uint8_t)rnd.Next<int32_t>(0, 256);
			d[y * tiledTexSize.x + x] = { idx, color };
		}
	}
#else
	// ensure content order
	XYi gridSize{ 9, 9 };
	XYi tiledTexSize{ (gridSize.x + 7) & ~7u, (gridSize.y + 7) & ~7u };
	tiledBGScale = gg.designSize.y / (float)gridSize.y / 32;
	gg.CoutN(std::format("gridSize: {} x {}", gridSize.x, gridSize.y));
	gg.CoutN(std::format("tiledBGScale: {}", tiledBGScale));
	auto secs = xx::NowEpochSeconds();
	auto d = std::make_unique<std::array<uint8_t, 2>[]>(tiledTexSize.x * tiledTexSize.y);
	for (int y = 0; y < gridSize.y; ++y) {
		for (int x = 0; x < gridSize.x; ++x) {
			auto idx = (uint8_t)y;
			auto color = (uint8_t)((x + 1) / 10.f * 255.f);
			d[y * tiledTexSize.x + x] = { idx, color };
		}
	}
#endif
	gg.CoutN(std::format("rnd fill data. secs = {}", xx::NowEpochSeconds(secs)));
	tiledData.Emplace(xx::LoadGLTiledTexture(d.get(), tiledTexSize.x, tiledTexSize.y, gridSize));
	gg.CoutN(std::format("load texture. secs = {}", xx::NowEpochSeconds(secs)));
}
