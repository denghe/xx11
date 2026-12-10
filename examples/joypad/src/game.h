#pragma once
#include "pch.h"
#include <tp_base.h>
#include <tp_joykb.h>

struct Game : xx::GameBaseEx {
	double runSeconds{};
	bool startInKeymapEditor{};
	bool escapeWasDown{};
	std::filesystem::path keymapLayoutFile;

	xx::Shared<xx::BMFont> font0;
	xx::Shared<xx::BMFont> font2;	// stroke
	Tp_base tp_base{};
	Tp_joykb tp_joykb{};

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
