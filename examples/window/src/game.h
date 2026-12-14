#pragma once
#include "pch.h"
#include <tp_base.h>
#include <tp_res.h>
// ...

struct Game : xx::GameBaseEx {
	static constexpr float cFps{ 120 };
	static constexpr float cDelta{ 1.f / cFps };

	bool startWithHDR{};	// --test bypasses the menu
	bool startWithUI{};	// --ui opens the UI controls scene
	bool startWithUIWindow{};	// --ui-window opens the overlapping and modal UI window scene
	bool startWithColorPicker{};	// --colorpicker opens the ColorPicker test scene
	bool startWithFrames{};	// --frames opens the FBX frame animation scene
	bool startWithGpuFrames{};	// --gpu-frames opens the D3D12 FBX frame animation scene
	bool startWithModelViewer{};	// --model-viewer opens the interactive GPU FBX model stand
	bool startWithSpreadsheet{};	// --spreadsheet opens the dense spreadsheet scene
	bool startWithChat{};	// --chat opens the LogView / TextInput chat scene
	double runSeconds{};
	float runStartTime{};
	bool runClockStarted{}, escapeDown{};
	int32_t fps{};

	// fonts
	// 0 / 2 : thickness( init by tp_base )
	xx::Shared<xx::BMFont> font0, font2;

	// tps
	Tp_base tp_base{};
	Tp_res tp_res{};
	// ...

	struct {
		xx::Frame tiled9;	// pixel: 32*9 * 32
	} pics;
	struct {
		xx::Shared<SoLoud::Wav> bgm1;
		xx::Shared<SoLoud::Wav> heart_jump;
	} wavs;


	void Init() override;
	void GLInit() override;
	void Update() override;
	void Draw() override;
	void Delay() override;
	void Stat() override;
	void OnResize(bool modeChanged_) override;
	void OnFocus(bool focused_) override;
	void OnMouseWheel(double xoffset, double yoffset) override;
	void OnExit() override;
};
extern Game gg;
