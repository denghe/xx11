#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_snake.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 290 }, gg.a5, 48).SetText("examples_phys2");
	ui->Make<xx::LabelButton>()->Init(2, { 0, 40 }, gg.a5, 30, "Snake").onClicked = [] {
		gg.SwitchScene<SceneSnake>();
	};
	ui->Make<xx::Label>()->Init(1, { 0, -40 }, gg.a5, 20).SetText(std::format("Physics / {}", xx::DXName));
	ui->Make<xx::Label>()->Init(1, { 0, -310 }, gg.a5, 17).SetText("Esc: Exit");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
