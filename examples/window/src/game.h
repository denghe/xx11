#pragma once
#include "pch.h"

struct Game : xx::GameBaseEx {
	static constexpr float cFps{ 120 };
	static constexpr float cDelta{ 1.f / cFps };

	bool startWithHDR{};	// --test bypasses the menu
	double runSeconds{};
	float runStartTime{};
	bool runClockStarted{}, escapeDown{};
	int32_t fps{};

	void Init() override;
	void GLInit() override;
	void Update() override;
	void Delay() override;
	void Stat() override;
	void OnResize(bool modeChanged_) override;
	void OnFocus(bool focused_) override;
	void OnExit() override;
};
extern Game gg;
