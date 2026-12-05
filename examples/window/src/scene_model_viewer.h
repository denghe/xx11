#pragma once
#include "pch.h"
#include "fbx_gpu_frame_baker.h"

struct SceneModelViewer : xx::SceneBase {
	xx::Frame frame;
	xx::Shared<xx::Node> ui;
	FbxGpuFrameBaker::BakeOptions bakeOptions;
	FbxGpuFrameBaker baker;
	FbxGpuFrameBaker::Transform modelTransform;
	FbxGpuFrameBaker::Vec3 cameraTarget{};
	float yawDegrees{}, pitchDegrees{ 4.f }, cameraDistance{ 0.78f };
	float mouseLastX{}, mouseLastY{};
	bool mouseWasDown{};
	bool playing{ true };
	bool dirty{ true };

	void Init();
	void Update() override;
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	void OnFocus(bool focused_) override;
	void RenderCurrentFrame();
};
