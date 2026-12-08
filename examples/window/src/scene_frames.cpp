#include "pch.h"
#include "game.h"
#include "scene_frames.h"
#include "scene_menu.h"
#include "fbx_frame_baker.h"

void SceneFrames::Init() {
	clips[0].title = "Cube Rotate / Take 001";
	clips[0].frames = FbxFrameBaker::Bake("res/fbx/cube_rotate.fbx", "Take 001", 12, 144, 144);
	clips[1].title = "Cube Scale / Take 001";
	clips[1].frames = FbxFrameBaker::Bake("res/fbx/cube_scale.fbx", "Take 001", 12, 144, 144);

	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 340 }, gg.a5, 38).SetText("FBX animation snapshots");
	ui->Make<xx::Label>()->Init(1, { -300, 245 }, gg.a5, 22).SetText(clips[0].title);
	ui->Make<xx::Label>()->Init(1, { 300, 245 }, gg.a5, 22).SetText(clips[1].title);
	ui->Make<xx::Label>()->Init(1, { -300, -195 }, gg.a5, 18).SetText(std::format("{} frames @ 12 fps", clips[0].frames.size()));
	ui->Make<xx::Label>()->Init(1, { 300, -195 }, gg.a5, 18).SetText(std::format("{} frames @ 12 fps", clips[1].frames.size()));
	ui->Make<xx::Label>()->Init(1, { 0, -330 }, gg.a5, 18).SetText("Esc: back to menu");
}

void SceneFrames::Update() {
	for (auto& clip : clips) {
		clip.elapsed += gg.delta;
		while (clip.elapsed >= frameDelay) {
			clip.elapsed -= frameDelay;
			clip.current = (clip.current + 1) % clip.frames.size();
		}
	}
}

void SceneFrames::Draw() {
	for (size_t i = 0; i < clips.size(); ++i) {
		auto x = i == 0 ? -300.f : 300.f;
		gg.Quad().DrawFrame(clips[i].frames[clips[i].current], xx::XY{ x, 25 } * gg.scale, 2.2f * gg.scale);
	}
	gg.DrawNode(ui);
}

void SceneFrames::OnResize(bool modeChanged_) {
	if (ui) ui->Resize(gg.scale);
}
