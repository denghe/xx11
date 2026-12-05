#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_hdr.h"
#include "scene_content.h"
#include "scene_s9.h"
#include "scene_ui.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 240 }, gg.a5, 48)("Main Menu");
	ui->Make<xx::LabelButton>()->Init(2, { 0, 120 }, gg.a5, 40)("HDR").onClicked = [] {
		gg.SwitchScene<SceneHDR>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, 20 }, gg.a5, 40)("Other Content").onClicked = [] {
		gg.SwitchScene<SceneContent>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, -80 }, gg.a5, 40)("S9 Scale9 Test").onClicked = [] {
		gg.SwitchScene<SceneS9>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, -180 }, gg.a5, 40)("UI Controls").onClicked = [] {
		gg.SwitchScene<SceneUI>();
	};
	ui->Make<xx::Label>()->Init(1, { 0, -280 }, gg.a5, 22)("Esc: Back to main menu / Exit from main menu");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
