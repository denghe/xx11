#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_snake.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 290 }, gg.a5, 48).SetText("examples_phys");
	ui->Make<xx::LabelButton>()->Init(2, {0, 40}, gg.a5, 30).SetTextFTR("snake").onClicked = [] {
		gg.SwitchScene<SceneSnake>();
	};
	ui->Make<xx::Label>()->Init(1, {0, -40}, gg.a5, 18).SetText("Dense overlapping tracks / one snake per track / adjustable count");
	ui->Make<xx::Label>()->Init(1, { 0, -310 }, gg.a5, 17).SetText("Esc: Exit");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
