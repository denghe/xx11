#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_meshing.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 290 }, gg.a5, 48).SetText("examples_meshing");
	ui->Make<xx::LabelButton>()->Init(2, {0, 40}, gg.a5, 30).SetTextFTR("Voxel terrain").onClicked = [] {
		gg.SwitchScene<SceneMeshing>();
	};
	ui->Make<xx::Label>()->Init(1, {0, -40}, gg.a5, 20).SetText("Greedy voxel meshing / D3D11");
	ui->Make<xx::Label>()->Init(1, { 0, -310 }, gg.a5, 17).SetText("Esc: Exit");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
