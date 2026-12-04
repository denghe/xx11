#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_hdr.h"
#include "scene_content.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 180 }, gg.a5, 48)(U"主菜单");
	ui->Make<xx::LabelButton>()->Init(2, { 0, 60 }, gg.a5, 40)("HDR").onClicked = [] {
		gg.SwitchScene<SceneHDR>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, -40 }, gg.a5, 40)(U"别的内容").onClicked = [] {
		gg.SwitchScene<SceneContent>();
	};
	ui->Make<xx::Label>()->Init(1, { 0, -170 }, gg.a5, 22)(U"Esc：返回主菜单 / 在主菜单退出");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
