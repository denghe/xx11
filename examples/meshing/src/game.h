#pragma once
#include "pch.h"
#include <tp_base.h>
// ...

struct Game : xx::GameBaseEx {
	static constexpr float cFps{ 120 };
	static constexpr float cDelta{ 1.f / cFps };

	bool escapeDown{};
	int32_t fps{};
	bool startWireframe{};
	bool startAutoEdit{};
	double runSeconds{};

	// fonts
	// 0 / 2 : thickness( init by tp_base )
	xx::Shared<xx::BMFont> font0, font2;

	// tps
	Tp_base tp_base{};
	// ...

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
