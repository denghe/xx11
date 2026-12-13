#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_keymap.h"
#include "scene_joyanim.h"
#include "scene_border_s9_test.h"
#include "scene_s9b_test.h"
#include "scene_settings.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 290 }, gg.a5, 48).SetText("examples_joypad");
	ui->Make<xx::LabelButton>()->Init(2, { 0, 190 }, gg.a5, 30).SetTextFTR(U"设置").onClicked = [] {
		gg.SwitchScene<SceneSettings>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, 95 }, gg.a5, 30).SetTextFTR(U"手柄功能映射").onClicked = [] {
		gg.SwitchScene<SceneKeymap>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, 0 }, gg.a5, 30).SetTextFTR("JoyAnim").onClicked = [] {
		gg.SwitchScene<SceneJoyAnim>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, -95 }, gg.a5, 30).SetTextFTR("BorderS9Test").onClicked = [] {
		gg.SwitchScene<SceneBorderS9Test>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, -190 }, gg.a5, 30).SetTextFTR("S9BTest").onClicked = [] {
		gg.SwitchScene<SceneS9BTest>();
	};
	ui->Make<xx::Label>()->Init(1, { 0, -310 }, gg.a5, 17).SetText("Esc: Back to main menu / Exit from main menu");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
