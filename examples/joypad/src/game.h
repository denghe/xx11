#pragma once
#include "pch.h"
#include <tp_base.h>

struct Game : xx::GameBaseEx {
	double runSeconds{};

	xx::Shared<xx::BMFont> font0;
	Tp_base tp_base{};

	void Init() override;
	void GLInit() override;
	void Update() override;
	void Stat() override;
	void OnResize(bool modeChanged_) override;
	void OnFocus(bool focused_) override;
	void OnMouseWheel(double xoffset, double yoffset) override;
	void OnExit() override;
};
extern Game gg;
