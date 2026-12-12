#include "pch.h"
#include "game.h"
#include "scene_menu.h"
#include "scene_hdr.h"
#include "scene_content.h"
#include "scene_s9.h"
#include "scene_ui.h"
#include "scene_ui_window.h"
#include "scene_frames.h"
#include "scene_frames_gpu.h"
#include "scene_model_viewer.h"
#include "scene_spreadsheet.h"
#include "scene_chat.h"
#include "scene_ui_colorpicker.h"

void SceneMenu::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 290 }, gg.a5, 48).SetText("Main Menu");
	ui->Make<xx::LabelButton>()->Init(2, { -290, 190 }, gg.a5, 30).SetTextFTR("HDR").onClicked = [] {
		gg.SwitchScene<SceneHDR>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { -290, 95 }, gg.a5, 30).SetTextFTR("Other Content").onClicked = [] {
		gg.SwitchScene<SceneContent>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { -290, 0 }, gg.a5, 30).SetTextFTR("S9 Scale9 Test").onClicked = [] {
		gg.SwitchScene<SceneS9>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { -290, -95 }, gg.a5, 30).SetTextFTR("UI Controls").onClicked = [] {
		gg.SwitchScene<SceneUI>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { -290, -190 }, gg.a5, 30).SetTextFTR("Chat").onClicked = [] {
		gg.SwitchScene<SceneChat>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 290, 190 }, gg.a5, 30).SetTextFTR("FBX Animation (CPU)").onClicked = [] {
		gg.SwitchScene<SceneFrames>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 290, 95 }, gg.a5, 30).SetTextFTR("FBX Animation (GPU)").onClicked = [] {
		gg.SwitchScene<SceneFramesGpu>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 290, 0 }, gg.a5, 30).SetTextFTR("Mage Model Stand").onClicked = [] {
		gg.SwitchScene<SceneModelViewer>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 290, -95 }, gg.a5, 30).SetTextFTR("Excel Spreadsheet").onClicked = [] {
		gg.SwitchScene<SceneSpreadsheet>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 290, -190 }, gg.a5, 30).SetTextFTR("ColorPicker").onClicked = [] {
		gg.SwitchScene<SceneColorPicker>();
	};
	ui->Make<xx::LabelButton>()->Init(2, { 0, -270 }, gg.a5, 24).SetTextFTR("UIWindow").onClicked = [] {
		gg.SwitchScene<SceneUIWindow>();
	};
	ui->Make<xx::Label>()->Init(1, { 0, -350 }, gg.a5, 17).SetText("Esc: Back to main menu / Exit from main menu");
}

void SceneMenu::Draw() {
	gg.DrawNode(ui);
}

void SceneMenu::OnResize(bool modeChanged_) {
	ui->Resize(gg.scale);
}
