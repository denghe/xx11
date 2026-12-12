#pragma once
#include "pch.h"
#include <tp_base.h>
// ...

struct Game : xx::GameBaseEx {
	static constexpr float cFps{ 120 };
	static constexpr float cDelta{ 1.f / cFps };

	bool escapeDown{};
	int32_t fps{};
	double runSeconds{};

	// fonts
	// 0 / 2 : thickness( init by tp_base )
	xx::Shared<xx::BMFont> font0, font2;

	// tps
	Tp_base tp_base{};
	// ...

	// snake sprites, packed into one atlas in GLInit so every part and every dot
	// can be submitted in a single batch (one texture -> one draw call)
	xx::Frame snakeHead{}, snakeBody{}, snakeTail{}, snakeDot{};
	static constexpr int32_t snakeDotTexSize{ 64 };	// snakeDot is a white disc of this size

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