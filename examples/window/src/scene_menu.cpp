#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_hdr.h"
#include "scene_content.h"
#include "scene_s9.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 180 }, gg.a5, 48)("Main Menu");
	ui->Make<xx::LabelButton>()->Init(2, { 0, 60 }, gg.a5, 40)("HDR").onClicked = [] {
		gg.SwitchScene<SceneHDR>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, -40 }, gg.a5, 40)("Other Content").onClicked = [] {
		gg.SwitchScene<SceneContent>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, -140 }, gg.a5, 40)("S9 Scale9 Test").onClicked = [] {
		gg.SwitchScene<SceneS9>();
	};
	ui->Make<xx::Label>()->Init(1, { 0, -240 }, gg.a5, 22)("Esc: Back to main menu / Exit from main menu");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
