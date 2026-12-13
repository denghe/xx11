#pragma once
#include "pch.h"
#include <tp_base.h>
#include <tp_joykb.h>
#include <tp_skin1.h>
// ... more include tps here

struct Game : xx::GameBaseEx {
	double runSeconds{};
	bool startInKeymap{};
	bool startInKeymapEditor{};
	bool startInJoyAnim{};
	bool startInBorderS9Test{};
	bool startInS9BTest{};
	bool startInSettings{};
	bool escapeWasDown{};
	std::filesystem::path keymapLayoutFile;

	Tp_base tp_base{};
	Tp_joykb tp_joykb{};
	Tp_skin1 tp_skin1{};
	// ... more tps here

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
