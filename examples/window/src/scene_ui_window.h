#pragma once
#include "pch.h"

struct SceneUIWindow : xx::SceneBase {
	struct Demo {
		xx::Weak<xx::Window> window;
		xx::Weak<xx::Node> body, stage;
		xx::Weak<xx::ScrollView> viewport;
		xx::Weak<xx::Image> arena, marker;
		xx::Weak<xx::Label> counter, scrollHint;
		float phase{};
		int32_t clicks{};
		bool paused{};
		void Layout();
		void Update(float delta);
	};

	xx::Shared<xx::Node> ui;
	xx::Weak<xx::TaskBar> taskBar;
	std::array<xx::Weak<xx::LabelButton>, 4> dockButtons;
	xx::Weak<xx::Label> status;
	std::vector<std::shared_ptr<Demo>> demos;
	int32_t nextId{};
	xx::Rnd rnd;

	void Init();
	void Update() override;
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	bool HandleESC();
	void AddWindow(bool modal = false, bool docked = true);
	void AddEmptyWindow();
	void ResetWindows();
	void SetTaskBarDockEdge(xx::TaskBar::DockEdge edge);
	void SetStatus(std::string_view text);
};
