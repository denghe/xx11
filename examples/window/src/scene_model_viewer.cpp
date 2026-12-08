#include "pch.h"
#include "game.h"
#include "scene_model_viewer.h"
#include "fbx_gpu_frame_baker.h"
#include <numbers>

namespace {
	constexpr float ToRadians = std::numbers::pi_v<float> / 180.f;
}

void SceneModelViewer::Init() {
	bakeOptions.framesPerSecond = 24;
	bakeOptions.maxFrames = 120;
	auto& render = bakeOptions.render;
	render.width = 512;
	render.height = 512;
	render.msaaSamples = 4;
	render.background = { 0.12f, 0.12f, 0.12f, 1.f };
	render.camera.autoFrame = true;
	render.camera.target = cameraTarget;
	render.camera.up = { 0.f, 1.f, 0.f };
	render.camera.verticalFovDegrees = 30.f;
	render.camera.nearPlane = 0.02f;
	render.camera.farPlane = 1000.f;
	render.ambientIntensity = 0.28f;
	render.diffuseIntensity = 0.9f;
	render.specularIntensity = 0.35f;
	render.exposure = 0.85f;
	render.toneMapping = true;
	render.textureFilter = FbxGpuFrameBaker::TextureFilter::Anisotropic;
	baker.Load("res/fbx/mage.fbx", "", bakeOptions);
	RenderCurrentFrame();

	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 355 }, gg.a5, 30).SetText("Mage / GPU FBX model stand");
	ui->Make<xx::Label>()->Init(1, { 0, -315 }, gg.a5, 18).SetText("Drag / WASD: orbit | Wheel / Q,E: zoom | Space: pause | [ ]: step | R: reset | Esc: back");
	ui->Make<xx::Label>()->Init(1, { 0, -350 }, gg.a5, 16).SetText("Mage preview | textured FBX material + GPU lighting, depth and MSAA");
}

void SceneModelViewer::RenderCurrentFrame() {
	auto yaw = yawDegrees * ToRadians;
	auto pitch = std::clamp(pitchDegrees, -80.f, 80.f) * ToRadians;
	auto cosPitch = std::cos(pitch);
	auto& camera = bakeOptions.render.camera;
	camera.position = {
		std::sin(yaw) * cosPitch,
		std::sin(pitch),
		std::cos(yaw) * cosPitch
	};
	camera.target = cameraTarget;
	camera.frameMargin = cameraDistance;
	frame = baker.RenderFrame(bakeOptions.render, modelTransform);
	dirty = false;
}

void SceneModelViewer::Update() {
	constexpr float orbitSpeed = 95.f;
	constexpr float zoomSpeed = 4.f;
	auto delta = gg.delta;
	auto mouseDown = static_cast<bool>(gg.mouse[GLFW_MOUSE_BUTTON_LEFT]);
	if (mouseDown && !mouseWasDown) {
		mouseLastX = gg.mousePos.x;
		mouseLastY = gg.mousePos.y;
	}
	if (mouseDown && mouseWasDown) {
		auto dx = gg.mousePos.x - mouseLastX;
		auto dy = gg.mousePos.y - mouseLastY;
		if (std::abs(dx) + std::abs(dy) > 0.01f) {
			yawDegrees -= dx * 0.4f;
			pitchDegrees = std::clamp(pitchDegrees - dy * 0.4f, -80.f, 80.f);
			dirty = true;
		}
	}
	mouseWasDown = mouseDown;
	mouseLastX = gg.mousePos.x;
	mouseLastY = gg.mousePos.y;
	if (gg.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP](0.01f)) {
		cameraDistance = std::max(0.75f, cameraDistance - 0.12f);
		dirty = true;
	}
	if (gg.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN](0.01f)) {
		cameraDistance = std::min(4.f, cameraDistance + 0.12f);
		dirty = true;
	}
	if (gg.keyboard[GLFW_KEY_A]) { yawDegrees -= orbitSpeed * delta; dirty = true; }
	if (gg.keyboard[GLFW_KEY_D]) { yawDegrees += orbitSpeed * delta; dirty = true; }
	if (gg.keyboard[GLFW_KEY_W]) { pitchDegrees = std::min(80.f, pitchDegrees + orbitSpeed * delta); dirty = true; }
	if (gg.keyboard[GLFW_KEY_S]) { pitchDegrees = std::max(-80.f, pitchDegrees - orbitSpeed * delta); dirty = true; }
	if (gg.keyboard[GLFW_KEY_Q]) { cameraDistance = std::max(0.75f, cameraDistance - zoomSpeed * delta); dirty = true; }
	if (gg.keyboard[GLFW_KEY_E]) { cameraDistance = std::min(4.f, cameraDistance + zoomSpeed * delta); dirty = true; }
	if (gg.keyboard[GLFW_KEY_SPACE].Once()) playing = !playing;
	auto stepBackward = gg.keyboard[GLFW_KEY_LEFT_BRACKET].Once();
	auto stepForward = gg.keyboard[GLFW_KEY_RIGHT_BRACKET].Once();
	if (stepBackward || stepForward) {
		playing = false;
		auto direction = static_cast<int>(stepForward) - static_cast<int>(stepBackward);
		baker.Seek(baker.AnimationTime() + direction / static_cast<double>(bakeOptions.framesPerSecond));
		dirty = true;
	}
	if (playing) dirty = baker.Update(gg.delta) || dirty;
	if (gg.keyboard[GLFW_KEY_R].Once()) {
		yawDegrees = 0.f;
		pitchDegrees = 4.f;
		cameraDistance = 0.78f;
		baker.Seek(0.0);
		playing = true;
		dirty = true;
	}
	if (dirty) RenderCurrentFrame();
}

void SceneModelViewer::Draw() {
	if (frame) gg.Quad().DrawFrame(frame, xx::XY{ 0, 5 } * gg.scale, gg.scale);
	gg.DrawNode(ui);
}

void SceneModelViewer::OnResize(bool modeChanged_) {
	if (ui) ui->Resize(gg.scale);
	dirty = true;
}

void SceneModelViewer::OnFocus(bool focused_) {
	if (!focused_) {
		mouseLastX = gg.mousePos.x;
		mouseLastY = gg.mousePos.y;
	}
}
