#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_snake.h"
#include "scene_snake_cpu.h"
#include "scene_bugs.h"
#include "scene_bugs_gpu.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 290 }, gg.a5, 48).SetText("examples_phys");
	ui->Make<xx::LabelButton>()->Init(2, {0, 120}, gg.a5, 30).SetTextFTR("snake (GPU)").onClicked = [] {
		gg.SwitchScene<SceneSnake>();
	};
	ui->Make<xx::Label>()->Init(1, {0, 76}, gg.a5, 16).SetText("compute solver / instanced outlines and markers");
	ui->Make<xx::LabelButton>()->Init(2, {0, 0}, gg.a5, 30).SetTextFTR("snake (CPU)").onClicked = [] {
		gg.SwitchScene<SceneSnakeCpu>();
	};
	ui->Make<xx::Label>()->Init(1, {0, -44}, gg.a5, 16).SetText("pure CPU reference / historical solver and Quad renderer");
	ui->Make<xx::LabelButton>()->Init(2, {0, -120}, gg.a5, 30).SetTextFTR("bugs (CPU)").onClicked = [] {
		gg.SwitchScene<SceneBugs>();
	};
	ui->Make<xx::Label>()->Init(1, {0, -164}, gg.a5, 16).SetText("wandering bug chains / space grid range hit / camera pan and zoom");
	ui->Make<xx::LabelButton>()->Init(2, {0, -240}, gg.a5, 30).SetTextFTR("bugs (GPU)").onClicked = [] {
		gg.SwitchScene<SceneBugsGpu>();
	};
	ui->Make<xx::Label>()->Init(1, {0, -284}, gg.a5, 16).SetText("compute solver / instanced draw / GPU range hit");
	ui->Make<xx::Label>()->Init(1, { 0, -340 }, gg.a5, 17).SetText("Esc: Exit");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
