#include "pch.h"
#include "game.h"
#include "scene_menu.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 290 }, gg.a5, 48).SetText("examples_meshing");
	ui->Make<xx::Label>()->Init(1, { 0, -310 }, gg.a5, 17).SetText("Esc: Exit");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
