#pragma once
#include "pch.h"
#include <numbers>
#include <vector>

// A snake built from three sprite kinds. Every part carries a blue attachment
// socket at its rear edge and a red plug at its front edge; a plug always sits
// on the parent's socket, and the socket limits the plug's relative angle.
struct SceneSnake : xx::SceneBase {
	struct Segment {
		xx::XY pos{};
		float angle{};		// radians, +x = 0, counter clockwise
		int32_t kind{};		// 0: head, 1: body, 2: tail
		float halfW{};		// world half width, used for the socket / plug offsets
		float lag{};		// distance behind the head along the path
	};

	struct PathPoint {
		xx::XY pos{};
		float angle{};		// tangent
		float s{};			// accumulated length
	};

	// sprites live in Game (packed into one atlas in GLInit, see game.cpp)
	// ui
	xx::Shared<xx::Node> ui;
	xx::Shared<xx::Slider> speedSlider, scaleSlider, partsSlider;
	xx::Shared<xx::TextInput> angleMinInput, angleMaxInput;
	xx::Shared<xx::LabelButton> angleApplyButton;

	std::vector<Segment> segs;
	std::vector<PathPoint> path;
	float pathTotal{}, pathS{};
	float drawScale{ 1 };

	// view: right button drag pans with inertia, wheel zooms around the cursor
	xx::XY camPos{};			// world point that sits at the screen center
	float camZoom{ 1.f };
	xx::XY camVel{};			// world units per second, only used while gliding
	xx::XY camDragLast{};		// mouse position of the previous frame while dragging
	bool camDragging{};
	double camWheel{};

	// settings
	float speed{ 260.f }, userScale{ 1.f };
	int32_t bodyCount{ 5 };
	float angleMin{ 150.f }, angleMax{ 210.f };
	bool showDots{ true };
	bool dotsDown{};
	bool resetDown{};

	// diagnostics (read by Game::Stat)
	float maxBend{}, maxGap{};
	int32_t segmentCount{};

	void Init();
	void Update() override;
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	void OnMouseWheel(double xoffset, double yoffset) override;

	void BuildPath();
	void PathAt(float s_, xx::XY& pos_, float& angle_) const;
	void Rebuild();
	void ApplyAngleInputs();
	void SyncAngleInputs();
	void UpdateCamera(float delta_);
	void ResetCamera();
	xx::Frame* FrameOf(int32_t kind_);
	float ViewScale() const;	// camera zoom * device scale
};