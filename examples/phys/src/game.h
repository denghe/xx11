#pragma once
#include "pch.h"
#include <tp_base.h>

struct PhysCheckBox : xx::CheckBox {
	void InitRow(int64_t z, XY pos, XY anchor, XY size, bool value, std::string_view text,
		xx::LabelButtonDefaults const& style);
	void ApplyLayout() override;
};

struct Game : xx::GameBaseEx {
	bool escapeDown{};
	bool startWithSnake{};
	bool startWithSnakeCpu{};
	bool startWithBugs{};
	bool startWithBugsGpu{};
	bool bugsGpuSmoke{};
	int bugsChains{};
	double bugsZoom{1};   // benchmark/entry zoom for both bugs scenes
	bool bugsNoBlend{};   // GPU bugs scene: alpha test instead of blending
	bool bugsDepth{};     // GPU bugs scene: depth-reject pixels an earlier sprite covered
	bool snakeSmoke{};
	int snakeTrackCount{8};
	std::string snakeBackend{"gpu"};
	int snakeBodies{5}, snakeBenchmarkFrames{};
	double snakeSpeed{160}, snakeScale{.55};
	bool snakeMarkers{true}, snakeGpuSmoke{};
	double runSeconds{};

	// fonts
	// 0 / 2 : thickness( init by tp_base )
	xx::Shared<xx::BMFont> font0, font2;

	// tps
	Tp_base tp_base{};
	xx::Frame snakeHead, snakeBody, snakeTail;
	xx::Frame bugHead, bugBody, bugTail;

	void Init() override;
	void GLInit() override;
	void Update() override;
	void Draw() override;
	void Stat() override;
	void OnResize(bool modeChanged_) override;
	void OnFocus(bool focused_) override;
	void OnMouseWheel(double xoffset, double yoffset) override;
	void OnExit() override;
};
extern Game gg;
