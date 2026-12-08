#include "pch.h"
#include "game.h"
#include "scene_frames_gpu.h"
#include "fbx_gpu_frame_baker.h"

void SceneFramesGpu::Init() {
	FbxGpuFrameBaker::Options options;
	options.framesPerSecond = 24;
	options.width = options.height = 384;
	options.msaaSamples = 4;
	options.camera.verticalFovDegrees = 42.f;
	options.camera.nearPlane = 0.05f;
	options.camera.farPlane = 500.f;
	options.camera.frameMargin = 1.2f;
	options.ambientIntensity = 0.32f;
	options.diffuseIntensity = 0.95f;
	options.specularIntensity = 0.35f;
	options.shininess = 48.f;
	options.exposure = 1.15f;

	clips[0].title = "Cube Rotate / GPU + 4x MSAA";
	clips[0].frames = FbxGpuFrameBaker::Bake("res/fbx/cube_rotate.fbx", "Take 001", options);
	clips[1].title = "Cube Scale / GPU + 4x MSAA";
	clips[1].frames = FbxGpuFrameBaker::Bake("res/fbx/cube_scale.fbx", "Take 001", options);

	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 350 }, gg.a5, 36).SetText("FBX GPU frame baker / 3D camera");
	ui->Make<xx::Label>()->Init(1, { -300, 265 }, gg.a5, 19).SetText(clips[0].title);
	ui->Make<xx::Label>()->Init(1, { 300, 265 }, gg.a5, 19).SetText(clips[1].title);
	ui->Make<xx::Label>()->Init(1, { 0, -230 }, gg.a5, 17).SetText("24 fps | 384 x 384 | FOV 42 deg | aspect 1:1 | near 0.05 | far 500");
	ui->Make<xx::Label>()->Init(1, { 0, -270 }, gg.a5, 17).SetText("Auto-fit camera | GPU depth + lighting + 4x MSAA | GPU-resident frames");
	ui->Make<xx::Label>()->Init(1, { 0, -350 }, gg.a5, 18).SetText("Esc: back to menu");
}

void SceneFramesGpu::Update() {
	for (auto& clip : clips) {
		clip.elapsed += gg.delta;
		while (clip.elapsed >= frameDelay) {
			clip.elapsed -= frameDelay;
			clip.current = (clip.current + 1) % clip.frames.size();
		}
	}
}

void SceneFramesGpu::Draw() {
	for (size_t i = 0; i < clips.size(); ++i) {
		auto x = i == 0 ? -300.f : 300.f;
		gg.Quad().DrawFrame(clips[i].frames[clips[i].current], xx::XY{ x, 35 } * gg.scale, 0.92f * gg.scale);
	}
	gg.DrawNode(ui);
}

void SceneFramesGpu::OnResize(bool modeChanged_) {
	if (ui) ui->Resize(gg.scale);
}
