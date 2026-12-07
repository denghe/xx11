#pragma once

namespace xx {

	// for game scene logic
	struct SceneBase {
		virtual ~SceneBase() = default;
		virtual void Update() {};
		virtual void Draw() {};
		virtual void OnResize(bool modeChanged_) {};
		virtual void OnFocus(bool focused_) {};
		virtual void OnMouseWheel(double xoffset, double yoffset) {};
	};

	// add scene support
	struct GameBaseEx : GameBase {
		xx::Shared<xx::SceneBase> scene, oldScene;

		template<typename T>
		xx::Shared<T>& MakeScene() {
			oldScene = std::move(scene);
			scene = xx::MakeShared<T>();
			return (xx::Shared<T>&)scene;
		}

		template<typename T>
		void SwitchScene() {
			delayUpdates.Emplace([this] {
				uiHandler.Reset();
				MakeScene<T>()->Init();
				oldScene.Reset();
			});
		}
	};

	/*
	* example:

	struct Scene : xx::SceneBase {
		xx::Shared<xx::Node> ui;
		xx::Camera cam;

		float time{}, timePool{}, timeScale{ 1 };
		void FixedUpdate();

		void Init();
		void Update() override;
		void Draw() override;
		void OnResize(bool modeChanged_) override;
		void OnFocus(bool focused_) override;
	};
	

	void Scene::Init() {
		ui.Emplace()->InitRoot(gg.scale);
		cam.Init(gg.scale, 1.f, 0);
		// ...
	}

	void Scene::Update() {
		auto d = float(std::min((float)gg.delta, gg.cMaxDelta) * timeScale);
		timePool += d;
		while (timePool >= gg.cDelta) {
			time += gg.cDelta;
			timePool -= gg.cDelta;
			FixedUpdate();
		}
	}

	void Scene::Draw() {
		// ...
		gg.DrawNode(ui);
	}

	void Scene::OnResize(bool modeChanged_) {
		ui->Resize(gg.scale);
		cam.SetBaseScale(gg.scale);
	}

	*/

}
