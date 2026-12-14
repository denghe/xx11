#include "xx_file.h"
#include "xx_zstd.h"
#include "xx_opus.h"
#include "xx_embeds.h"
#include "xx_gamebase.h"
#include "xx_console.h"
#include "xx_spine.h"
#include "xx_ui_scrollview.h"
#include <typeinfo>

#ifdef _WIN32
#include <mmsystem.h>   // timeBeginPeriod / timeEndPeriod
#endif

namespace xx {
	
    /**************************************************************************************************/
    // xx_game.h
    /**************************************************************************************************/

#ifdef __APPLE__
    void MacSelectASCIIInputSource();
#endif

    // Call from Init or Run.
    void GameBase::DisableIME() {
        imeDisabled = true;
#ifdef WIN32
        ImmDisableIME(0);
#elif defined(__APPLE__)
        MacSelectASCIIInputSource();
#endif
    }

    void GameBase::ExecuteDelayUpdates() {
        for (int32_t i = 0, e = delayUpdates.len; i < e; ++i) {
            delayUpdates[i]();
        }
    	delayUpdates.Clear();
    }

    // Recalculate layout after a window resize.
    void GameBase::ResizeCalc() {
        worldMinXY = -windowSize * 0.5f;
        worldMaxXY = windowSize * 0.5f;
        if (windowSize.x / designSize.x > windowSize.y / designSize.y) {
            scale = windowSize.y / designSize.y;
            size.y = designSize.y;
            size.x = windowSize.x / scale;
        }
        else {
            scale = windowSize.x / designSize.x;
            size.x = designSize.x;
            size.y = windowSize.y / scale;
        }
        size_2 = size * 0.5f;

        p7 = { -size_2.x, +size_2.y }; p8 = { 0, +size_2.y }; p9 = { +size_2.x, +size_2.y };
        p4 = { -size_2.x, 0 }; p5 = { 0, 0 }; p6 = { +size_2.x, 0 };
        p1 = { -size_2.x, -size_2.y }; p2 = { 0, -size_2.y }; p3 = { +size_2.x, -size_2.y };
    };

    // for framebuffer only
    void GameBase::SetWindowSize(XY siz) {
        if (siz.x < 1.f) siz.x = 1.f;
        if (siz.y < 1.f) siz.y = 1.f;
        windowSize = siz;
        ResizeCalc();
    }

    void GameBase::GLViewport() {
        DXViewport((int)windowSize.x, (int)windowSize.y);
    }

    void GameBase::GLClear(RGBA8 c) {
        DXClear(c);
    }

	void GameBase::SetDefaultGLClearColor(RGBA8 c) {
		clearColor = c;
	}

    void GameBase::GLBlendFunc(std::array<uint32_t, 3> const& args) {
        if (blend != args) {
            ShaderEnd();
            blend = args;
            DXSetBlend(args);
        }
    }

    void GameBase::GLBlendFunc() {
        blend = blendDefault;
        DXSetBlend(blendDefault);
    }


    void GameBase::SetBlendPremultipliedAlpha(bool e_) {
        if (e_) {
            GLBlendFunc({ GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_FUNC_ADD });
        }
        else {
            GLBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_FUNC_ADD });
        }
    }

    void GameBase::SetDefaultBlendPremultipliedAlpha(bool e_) {
        if (e_) {
            blendDefault = { GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_FUNC_ADD };
        }
        else {
            blendDefault = { GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_FUNC_ADD };
        }
    }

    void GameBase::ShaderEnd() {
        if (shader) {
            shader->End();
            shader = {};
        }
    }
    
    std::string GameBase::ToSearchPath(std::string_view dir) {
        std::string s;

        dir = Trim(dir);
        if (dir.empty()) {
            printf("dir is empty");
            throw dir;
        }

        // Replace backslashes with forward slashes and remove .\ and ./ sequences.
        for (size_t i = 0, siz = dir.size(); i < siz; i++) {
            if (dir[i] == '.' && (dir[i + 1] == '\\' || dir[i + 1] == '/')) {
                ++i;
                continue;
            }
            else if (dir[i] == '\\') {
                s.push_back('/');
            }
            else {
                s.push_back(dir[i]);
            }
        }
        if (s.empty()) {
            printf("dir is empty");
            throw dir;
        }

        // Ensure the path ends with '/'.
        if (s.back() != '/') {
            s.push_back('/');
        }

        return s;
    }

    void GameBase::SearchPathAdd(std::string_view dir, bool insertToFront) {
        auto s = ToSearchPath(dir);
        if (!IsAbsolutePathName(s)) {
            s.insert(0, rootPath);
        }

        if (insertToFront) {
            searchPaths.insert(searchPaths.begin(), std::move(s));
        }
        else {
            searchPaths.push_back(std::move(s));
        }
    }

    // Search for fn in searchPaths; return an empty string if no match is found.
    std::string GameBase::GetFullPath(std::string_view fn, bool fnIsFileName) {
        // prepare
        fn = Trim(fn);

        // is absolute path?
        if (IsAbsolutePathName(fn))
            return std::string(fn);

		// no search path?
		if (searchPaths.empty()) {
			auto cp = std::filesystem::current_path();
			tmpPath = cp / (std::u8string_view&)fn;
			if (std::filesystem::exists(tmpPath)) {
				if (fnIsFileName && std::filesystem::is_regular_file(tmpPath)
					|| std::filesystem::is_directory(tmpPath)) {
					return U8AsString(tmpPath.u8string());
				}
			}
			// not found
			return {};
		}

        // Search each configured path.
        for (size_t i = 0, e = searchPaths.size(); i < e; ++i) {
            tmpPath = (std::u8string&)searchPaths[i];
            tmpPath /= (std::u8string_view&)fn;
			if (std::filesystem::exists(tmpPath)) {
				if (fnIsFileName && std::filesystem::is_regular_file(tmpPath)
					|| std::filesystem::is_directory(tmpPath)) {
					return U8AsString(tmpPath.u8string());
				}
			}
        }
        // not found
        return {};
    }


	Data GameBase::LoadFileDataWithFullPath(std::string_view fp) {
		auto d = ReadAllBytes_sv(fp);
		if (!d) return d;
		TryZstdDecompress(d);
		return d;
	}

	// Resolve the file path and read all file data.
	Data GameBase::LoadFileData(std::string_view fn) {
		auto p = GetFullPath(fn);
		if (p.empty()) throw fn;
		return LoadFileDataWithFullPath(p);
	}

	// copy or decompress
	Data GameBase::LoadDataFromData(uint8_t const* buf, size_t len) {
		if (IsZstdCompressedData(buf, len)) {
			Data d;
			ZstdDecompress({ (char*)buf, len }, d);
			return d;
		}
		return { buf, len };
	}

	Data GameBase::LoadDataFromData(Span d) {
		return LoadDataFromData((uint8_t*)d.buf, d.len);
	}

    Shared<GLTexture> GameBase::LoadTextureFromData(void* buf_, size_t len_, bool pngAutoPremultiplyAlpla_) {
		if (IsZstdCompressedData(buf_, len_)) {	// zstd
			Data d;
			ZstdDecompress({ (char*)buf_, len_ }, d);
			return MakeShared<GLTexture>(LoadGLTexture(d));
		}
        return MakeShared<GLTexture>(LoadGLTexture(buf_, len_, pngAutoPremultiplyAlpla_));
    }

	Shared<GLTexture> GameBase::LoadTextureFromData(Span d, bool pngAutoPremultiplyAlpla_) {
		return LoadTextureFromData(d.buf, d.len, pngAutoPremultiplyAlpla_);
	}

    Shared<GLTexture> GameBase::LoadTexture(std::string_view fn, bool pngAutoPremultiplyAlpla_) {
		auto fp = GetFullPath(fn);
		auto d = ReadAllBytes_sv(fp);
		return LoadTextureFromData(d, pngAutoPremultiplyAlpla_);
    }




	GameBase::GameBase() {
		instance = this;
		console.Emplace();
	}

	GameBase::~GameBase() {
		console.Reset();       // release console nodes before the engine members go away
        DXShutdown();
        GamepadTerminate();
		if (wnd) {
            delete wnd;
			wnd = {};
		}
#ifdef WIN32
        if (eventForDelay) {
            CloseHandle((HANDLE)eventForDelay);
            eventForDelay = {};
        }
        timeEndPeriod(1);
#endif
	}

	void GameBase::SetMousePointerVisible(bool visible_) {
        if (wnd) wnd->SetCursorVisible(visible_);
	}

    void GameBase::SetMinimumWindowSize(XY size_) {
        if (!wnd) return;
        if (size_.x == 0 || size_.y == 0) size_ = designSize;
        wnd->SetMinimumClientSize((int)size_.x, (int)size_.y);
        auto client = wnd->ClientSize();
        if (wnd->Mode() == SystemWindowMode::Windowed
            && (client.width < size_.x || client.height < size_.y)) {
            wnd->SetMode(SystemWindowMode::Windowed,
                std::max(client.width, (int)size_.x), std::max(client.height, (int)size_.y));
        }
    }

	void GameBase::SetFullScreenMode(XY size_) {
        if (!wnd) return;
        auto size = size_.x > 0 && size_.y > 0
            ? size_ : XY{ (float)SystemWindow::PrimaryMonitorSize().width, (float)SystemWindow::PrimaryMonitorSize().height };
        if (wnd->SetMode(SystemWindowMode::Fullscreen, (int)size.x, (int)size.y)) {
            isFullScreen = true;
            isBorderless = false;
            pendingModeChange = true;
        }
	}

	void GameBase::SetWindowMode(XY size_) {
        if (!wnd) return;
        if (size_.x == 0 || size_.y == 0) size_ = designSize;
        if (wnd->SetMode(SystemWindowMode::Windowed, (int)size_.x, (int)size_.y)) {
            isFullScreen = false;
            isBorderless = false;
            pendingModeChange = true;
        }
	}

	void GameBase::SetBorderlessMode(bool b) {
        if (!wnd) return;
        if (b) {
            if (wnd->SetMode(SystemWindowMode::Borderless)) {
                isFullScreen = true;
                isBorderless = true;
                pendingModeChange = true;
            }
        }
        else {
            SetWindowMode();
        }
	}

	// example: SleepSecs(cDelta - (PlatformTime() - time));
	void GameBase::SleepSecs(double secs) {
#ifdef WIN32
		if (secs > 0) {
			WaitForSingleObjectEx((HANDLE)eventForDelay, DWORD(secs * 1000.0 + 0.5), FALSE);
		}
#else
		for (; secs > 0.003; secs -= 0.003) Sleep(3);
#endif
	}




	Shared<SoLoud::Wav> GameBase::LoadSoundSourceFromData(uint8_t* buf, size_t len, bool looping) {
		assert(!IsZstdCompressedData(buf, len));
		auto rtv = MakeShared<SoLoud::Wav>();
		auto numChannels = LoadOpusMemory(tmpFloats, buf, len);
		assert(numChannels > 0);
		auto r = rtv->loadRawWaveInterleaved(tmpFloats.buf, tmpFloats.len, numChannels);
		assert(!r);
		if (looping) {
			rtv->setLooping(true);
		}
		return rtv;
	}

	Shared<SoLoud::Wav> GameBase::LoadSoundSourceFromData(Span data_, bool looping) {
		return LoadSoundSourceFromData(data_.buf, data_.len, looping);
	}

	Shared<SoLoud::Wav> GameBase::LoadSoundSource(std::string_view fn, bool looping) {
		auto d = LoadFileData(fn);
		assert(d);
		return LoadSoundSourceFromData(d.buf, d.len, looping);
	}

	unsigned int GameBase::GetActiveVoiceCount() {
		return sound.GetActiveVoiceCount();
	}

	SoLoud::handle GameBase::PlayAudio(Shared<SoLoud::Wav> const& ss_, float volume_, float pan_, float speed_) {
		if (mute || audioVolume < 0.01f) return 0;
		return sound.Play(ss_, volume_ * audioVolume, pan_, speed_);
	}

	SoLoud::handle GameBase::PlayMusic(Shared<SoLoud::Wav> const& ss_, float volume_, float pan_, float speed_, bool loop_) {
		if (mute) volume_ = 0.f;
		return sound.PlayBGM(ss_, volume_ * musicVolume, pan_, speed_, loop_);
	}


	void GameBase::SetMasterVolume(float v_) {
		masterVolume = v_;
		sound.soloud->setGlobalVolume(v_);
	}
	void GameBase::SetAudioVolume(float v_) {
		audioVolume = v_;
	}
	void GameBase::SetMusicVolume(float v_) {
		musicVolume = v_;
		sound.SetBGMVolume(v_);
	}
	void GameBase::SetMute(bool m_) {
		mute = m_;
		if (m_) {
			sound.StopAll(false);
			sound.SetBGMVolume(0.f);
		}
		else {
			sound.SetBGMVolume(musicVolume);
		}
	}



	namespace {
		// An active modal has already been checked all the way to the UI root.
		template<typename T>
		T* FindUIInputRoot(T* node, Node const* modal = nullptr) {
			while (node) {
				if (node == modal) return node;
				if (!node->IsShown() || !node->enabled) return nullptr;
				auto parent = node->parent.TryGetPointer();
				if (!parent) return !modal && !node->parent.h && node->isUIRoot ? node : nullptr;
				auto index = node->indexAtParentChildren;
				if (index < 0 || index >= parent->children.len || parent->children[index].pointer != node) return nullptr;
				node = parent;
			}
			return nullptr;
		}

		Node const* ActiveUIModal(GameBase const& game) {
			for (auto i = game.uiModalStack.len - 1; i >= 0; --i) {
				auto node = game.uiModalStack[i].TryGetPointer();
				if (FindUIInputRoot(node)) return node;
			}
			return {};
		}
	}

	bool GameBase::IsUIInputAllowed(Node const* node_) const {
		return FindUIInputRoot(node_, ActiveUIModal(*this)) != nullptr;
	}

	Node* GameBase::GetUIInputRoot(Node* owner) const {
		return FindUIInputRoot(owner, ActiveUIModal(*this));
	}

	GameBase::UIHoverCacheSuspension::UIHoverCacheSuspension(GameBase& game_)
		: game(game_), enabled(game_.uiHoverCacheEnabled) {
		game.uiHoverCacheEnabled = false;
		game.uiHoverCacheValid = false;
	}

	GameBase::UIHoverCacheSuspension::~UIHoverCacheSuspension() {
		game.uiHoverCacheValid = false;
		game.uiHoverCacheEnabled = enabled;
	}

	bool GameBase::IsUIHoverAllowed(Node const* node_) const {
		return QueryUIHover(node_, false);
	}

	bool GameBase::IsUIScrollViewHoverAllowed(Node const* node_) {
		// Authorize only the initial hover query in the audited Update body.
		// Queries from user code always remain live and cannot populate the cache.
		auto reuse = uiHoverCacheEnabled;
		uiHoverCacheEnabled = false;
		return QueryUIHover(node_, reuse);
	}

	bool GameBase::QueryUIHover(Node const* node_, bool reuse) const {
		if (!IsUIInputAllowed(node_) || !node_->PosInArea(mousePos)) return false;
		auto point = uiGrid.worldSize * .5f + mousePos;
		if (point.x < 0 || point.y < 0 || point.x >= uiGrid.worldSize.x || point.y >= uiGrid.worldSize.y) return false;
		auto cell = (point * uiGrid._1_cellSize).As<int32_t>();
		if (reuse && uiHoverCacheValid && uiHoverCachePosition == mousePos
			&& (!uiHoverCacheTop.h || uiHoverCacheTop)) {
			auto top = uiHoverCacheTop.TryGetPointer();
			return !top || node_->Owns(top);
		}
		Node const* top{};
		// Read the cell directly so hover checks cannot replace an active event query.
		for (auto index : uiGrid.cells[cell.y * uiGrid.gridSize.x + cell.x]) {
			auto candidate = static_cast<Node const*>(uiGrid.NodeAt(index).ud);
			if (!candidate || !IsUIInputAllowed(candidate) || !candidate->PosInArea(mousePos)) continue;
			if (!top || candidate->z > top->z) top = candidate;
		}
		if (reuse) {
			uiHoverCacheTop = top ? WeakFromThis(const_cast<Node*>(top)) : Weak<Node>{};
			uiHoverCachePosition = mousePos;
			uiHoverCacheValid = true;
		}
		return !top || node_->Owns(top);
	}

	void GameBase::CancelUIMouseHandler() {
		if (auto handler = uiHandler.Lock()) {
			if (handler->IsBaseOf<MouseEventHandlerNode>()) static_cast<MouseEventHandlerNode*>(handler.pointer)->pressedInScissor = false;
			handler->hovered = false;
			if (handler->IsBaseOf<InteractionNode>()) static_cast<InteractionNode*>(handler.pointer)->LostFocus();
			if (uiHandler.TryGetPointer() == handler.pointer) uiHandler.Reset();
		}
	}

	void GameBase::PushUIModal(Weak<Node> node_) {
		auto node = node_.Lock();
		if (!node) return;
		RemoveUIModal(node.pointer);
		uiModalStack.Emplace(std::move(node_));
		if (uiHandler && !IsUIInputAllowed(uiHandler.TryGetPointer())) CancelUIMouseHandler();
		GetUIKeyboardHandler();
	}

	void GameBase::RemoveUIModal(Node const* node_) {
		for (auto i = uiModalStack.len - 1; i >= 0; --i) {
			if (!uiModalStack[i] || uiModalStack[i].TryGetPointer() == node_) uiModalStack.RemoveAt(i);
		}
	}

	void GameBase::HandleMouseMove(XY mp_) {
		mousePos = mp_;
		UpdateUILayout();

		// A single move can cross both the button edge and the drag threshold.
		if (auto node = uiHandler.TryGetPointer(); node && node->IsBaseOf<MouseEventHandlerNode>()
			&& static_cast<MouseEventHandlerNode*>(node)->pressedInScissor) {
			auto handler = uiHandler.Lock();
			if (!IsUIInputAllowed(node)) CancelUIMouseHandler();
			else static_cast<MouseEventHandlerNode*>(node)->OnMouseMove();
			return;
		}

		// search
		uiGrid.ForeachPoint(uiGrid.worldSize * 0.5f + mousePos);

		// search results -> tmpZNodes
		for (auto& i : uiGrid.results) {
			auto o = (Node*)uiGrid.NodeAt(i).ud;
			assert(o->typeId >= 10);
			tmpZNodes.Emplace(o->z, o);
		}

		// Sort by z in descending order.
		std::sort(tmpZNodes.buf, tmpZNodes.buf + tmpZNodes.len
			, ZNode::GreaterThanComparer);

		// Convert to weak references.
		for (auto& zn : tmpZNodes) {
			tmpWNodes.Emplace(WeakFromThis((MouseEventHandlerNode*)zn.n));
		}

		// try dispatch
		for (auto& w : tmpWNodes) {
			if (!w || !IsUIInputAllowed(w.TryGetPointer())) continue;
			if (!w->PosInScissor(mousePos)) continue;
			if (w->OnMouseMove()) break;
		}

		// cleanup
		tmpZNodes.Clear();
		tmpWNodes.Clear();
	}

	void GameBase::HandleMouseButtonPressed(int32_t idx) {
		UpdateUILayout();
		// Known issue: macOS may send duplicate messages when a button toggles fullscreen.
		auto keyboardHandler = GetUIKeyboardHandler();
		auto keyboardFocusVersion = uiKeyboardFocusVersion;
		if (keyboardHandler && !keyboardHandler->PosInArea(mousePos)) {
			SetUIKeyboardHandler({});
		}
		// search
		uiGrid.ForeachPoint(uiGrid.worldSize * 0.5f + mousePos);

		// search results -> tmpZNodes
		for (auto& i : uiGrid.results) {
			auto o = (Node*)uiGrid.NodeAt(i).ud;
			assert(o->typeId >= 10);
			tmpZNodes.Emplace(o->z, o);
		}

		// Sort by z in descending order.
		std::sort(tmpZNodes.buf, tmpZNodes.buf + tmpZNodes.len
			, ZNode::GreaterThanComparer);

		// Convert to weak references.
		for (auto& zn : tmpZNodes) {
			tmpWNodes.Emplace(WeakFromThis((MouseEventHandlerNode*)zn.n));
		}

		bool allowedPress = !ActiveUIModal(*this);
		// try dispatch
		for (auto& w : tmpWNodes) {
			if (!w || !IsUIInputAllowed(w.TryGetPointer())) continue;
			if (!w->PosInScissor(mousePos)) continue;
			auto target = w.Lock();
			allowedPress = true;
			for (auto ancestor = target->parent.Lock(); ancestor;) {
				auto next = ancestor->parent.Lock();
				ancestor->OnDescendantMouseDown();
				ancestor = std::move(next);
			}
			if (!IsUIInputAllowed(target.pointer)) continue;
			if (target->OnMouseDown(idx)) {
				// A callback may move focus away and then restore the original control.
				if (keyboardHandler && target.pointer != keyboardHandler.pointer
					&& uiKeyboardFocusVersion == keyboardFocusVersion
					&& uiKeyboardHandler.TryGetPointer() == keyboardHandler.pointer) {
					SetUIKeyboardHandler({});
				}
				break;
			}
		}

		// cleanup
		tmpZNodes.Clear();
		tmpWNodes.Clear();

		// update mouse state
		if (allowedPress) mouse[idx].Press();
	}

	void GameBase::HandleMouseButtonReleased(int32_t idx) {
		UpdateUILayout();
		if (!mouse[idx]) return;
		auto handler = uiHandler.Lock();
		mouse[idx].Release();
		if (handler && handler->IsBaseOf<MouseEventHandlerNode>()) {
			auto target = static_cast<MouseEventHandlerNode*>(handler.pointer);
			if (IsUIInputAllowed(target)) target->OnMouseUp(idx);
			else if (target->pressedInScissor) CancelUIMouseHandler();
		}
	}

	void GameBase::HandleMouseWheel(double xoffset, double yoffset) {
		UpdateUILayout();
		if (yoffset > 0) {
			mouse[GLFW_MOUSE_BUTTON_LAST + 1].Press();
			wheelTimeouts[0] = time + 0.05f;
		}
		else if (yoffset < 0) {
			mouse[GLFW_MOUSE_BUTTON_LAST + 2].Press();
			wheelTimeouts[1] = time + 0.05f;
		}
		if (xoffset > 0) {
			mouse[GLFW_MOUSE_BUTTON_LAST + 3].Press();
			wheelTimeouts[2] = time + 0.05f;
		}
		else if (xoffset < 0) {
			mouse[GLFW_MOUSE_BUTTON_LAST + 4].Press();
			wheelTimeouts[3] = time + 0.05f;
		}
		OnMouseWheel(xoffset, yoffset);
	}

	void GameBase::HandleKeyboardPressed(int32_t idx) {
		keyboard[idx].Press();
	}

	void GameBase::HandleKeyboardReleased(int32_t idx) {
		keyboard[idx].Release();
	}

	void GameBase::SetUIKeyboardHandler(Weak<MouseEventHandlerNode> handler_) {
		if (handler_ && !IsUIInputAllowed(handler_.TryGetPointer())) handler_.Reset();
		if (uiKeyboardHandler.h == handler_.h) return;
		UIHoverCacheSuspension hoverScope(*this);
		auto previous = uiKeyboardHandler.Lock();
		uiKeyboardHandler = std::move(handler_);
		++uiKeyboardFocusVersion;
		uiKeyboardRoot.Reset();
		if (auto current = uiKeyboardHandler.Lock()) {
			Shared<Node> root = current;
			while (auto p = root->parent.Lock()) {
				root = std::move(p);
			}
			uiKeyboardRoot = WeakFromThis(root.pointer);
		}
		// Publish the new handler before user code, which may change focus again.
		if (previous) previous->OnKeyboardFocusLost();
	}

	Shared<MouseEventHandlerNode> GameBase::GetUIKeyboardHandler() {
		auto handler = uiKeyboardHandler.Lock();
		if (!handler) {
			uiKeyboardHandler.Reset();
			uiKeyboardRoot.Reset();
			return {};
		}
		bool valid = bool(handler->parent) && bool(uiKeyboardRoot) && IsUIInputAllowed(handler.pointer);
		Shared<Node> current = handler;
		while (valid) {
			if (!current->IsShown() || !current->enabled) {
				valid = false;
				break;
			}
			auto p = current->parent.Lock();
			if (!p) {
				valid = !current->parent.h && current.pointer == uiKeyboardRoot.TryGetPointer();
				break;
			}
			auto index = current->indexAtParentChildren;
			if (index < 0 || index >= p->children.len || p->children[index].pointer != current.pointer) {
				valid = false;
				break;
			}
			current = std::move(p);
		}
		if (!valid) {
			SetUIKeyboardHandler({});
			return {};
		}
		return handler;
	}

	void GameBase::ShowConsole() {
		if (console) console->Show();
	}

	void GameBase::HideConsole() {
		if (console) console->Hide();
	}

	void GameBase::ToggleConsole() {
		if (!console) return;
		if (console->visible) console->Hide();
		else console->Show();
	}

	void GameBase::HandleKey(int32_t key_, int32_t action_, int32_t mods_) {
		if (key_ < 0 || key_ > GLFW_KEY_LAST) return;
		UpdateUILayout();
		if (consoleToggleKey && key_ == consoleToggleKey) {
			constexpr int32_t modifierMask{ GLFW_MOD_CONTROL | GLFW_MOD_SHIFT | GLFW_MOD_ALT | GLFW_MOD_SUPER };
			bool matchesMods = (mods_ & modifierMask) == consoleToggleMods;
			if (consoleToggleDown || (action_ == GLFW_PRESS && matchesMods)) {
				// Consume the entire shortcut, even if its modifiers are released first.
				if (action_ == GLFW_PRESS && !consoleToggleDown) {
					consoleToggleDown = true;
					ToggleConsole();
				}
				else if (action_ == GLFW_RELEASE) {
					consoleToggleDown = false;
				}
				return;
			}
		}
		auto handler = GetUIKeyboardHandler();
		bool handled = handler && handler->OnKey(key_, action_, mods_);
		if (action_ == GLFW_RELEASE || handled) {
			HandleKeyboardReleased(key_);
		}
		else if (action_ == GLFW_PRESS) {
			HandleKeyboardPressed(key_);
		}
	}

	void GameBase::HandleChar(char32_t c_) {
		UpdateUILayout();
		if (auto handler = GetUIKeyboardHandler()) {
			handler->OnChar(c_);
		}
	}

	void GameBase::HandleJoystickConnected(int jid) {
        for (auto const& existing : joys) if (existing.jid == jid) return;
		auto& joy = joys.Emplace();
		joy.Init(&time);
		joy.jid = jid;
		if (auto s = GamepadName(jid)) joy.name = s;
	}

	void GameBase::HandleJoystickDisconnected(int jid) {
		for (int i = 0; i < joys.len; ++i) {
			if (joys[i].jid == jid) {
				joys.RemoveAt(i);
				break;
			}
		}
	}

	void GameBase::UpdateUILayout() {
		// Layout callbacks may dispatch input or recursively request synchronization.
		if (updatingUILayout) return;
		if (uiLayoutUpdates.Empty() && uiWindowParents.Empty() && !uiHandler && !uiKeyboardHandler) return;
		updatingUILayout = true;
		auto guard = MakeScopeGuard([&] { updatingUILayout = false; });
		UIHoverCacheSuspension hoverScope(*this);
		// Resolve the cutoff before descendants synchronize their own layout,
		// including virtualized log rows and popups attached outside the window.
		for (auto i = uiWindowParents.len - 1; i >= 0; --i) {
			auto parent = uiWindowParents[i].TryGetPointer();
			if (!parent || !parent->UpdateWindowCulling()) uiWindowParents.SwapRemoveAt(i);
		}
		if (uiHandler && uiHandler->IsCulledInTree()) CancelUIMouseHandler();
		if (uiKeyboardHandler && uiKeyboardHandler->IsCulledInTree()) SetUIKeyboardHandler({});
		if (uiLayoutUpdates.Empty()) return;
		// Keep weak references alive, but verify the live slot before each callback:
		// a preceding LogView refresh may suspend a whole subtree or reuse its slots.
		auto pending = uiLayoutUpdates.Clone();
		for (int32_t i = 0; i < pending.len; ++i) {
			if (i >= uiLayoutUpdates.len || uiLayoutUpdates[i].h != pending[i].h) continue;
			if (auto node = pending[i].Lock()) node->UpdateLayout();
			else uiLayoutUpdates[i].Reset();
		}
	}

	void GameBase::UpdateUI() {
		UIHoverCacheSuspension hoverScope(*this);
		UpdateUILayout();
		uiCursor = uiCursor_arrow;
		for (int32_t i = uiAutoUpdates.len - 1; i >= 0; --i) {
			if (i >= uiAutoUpdates.len) continue;
			auto w = uiAutoUpdates[i];
			auto o = w.Lock();
			if (o && ActiveUIModal(*this) && !IsUIInputAllowed(o.pointer)) continue;
			// Derived controls may override Update even with an inherited typeId.
			// Only the exact built-in ScrollView has audited mutation boundaries.
			auto reuseHover = o && typeid(*o.pointer) == typeid(ScrollView);
			if (!reuseHover) uiHoverCacheValid = false;
			uiHoverCacheEnabled = reuseHover;
			// Callbacks may suspend or replace registrations, or release this node.
			auto remove = !o || o->Update();
			uiHoverCacheEnabled = false;
			if (!reuseHover) uiHoverCacheValid = false;
			if (remove && i < uiAutoUpdates.len && uiAutoUpdates[i].h == w.h) {
				uiAutoUpdates.SwapRemoveAt(i);
			}
		}
		UpdateUILayout();
	}

	void GameBase::BaseUpdate() {
		// Check for sound device problems.
		if (sound.Update()) {
			OnSoundDeviceReset();
		}
		GetUIKeyboardHandler();
		UpdateUI();

		// Update the state of all joysticks.
        GamepadPoll();
        for (int jid = GLFW_JOYSTICK_1; jid <= GLFW_JOYSTICK_LAST; ++jid) {
            bool present = GamepadPresent(jid);
            int index = -1;
            for (int32_t i = 0; i < joys.len; ++i) {
                if (joys[i].jid == jid) {
                    index = i;
                    break;
                }
            }
            if (present && index < 0) {
                HandleJoystickConnected(jid);
            }
            else if (!present && index >= 0) {
                HandleJoystickDisconnected(jid);
            }
        }
        for (int32_t k = 0; k < joys.len; ++k) {
            auto& j = joys[k];
            GamepadState gs;
            if (GamepadGetState(j.jid, gs)) {
                // ABXY SELECT START ....
                for (auto i = 0; i <= GLFW_GAMEPAD_BUTTON_LAST; i++) {
                    auto& jb = j.btns[i];
                    if (gs.buttons[i]) {
                        if (!jb) jb.Press();
                    }
                    else {
                        jb.Release();
                    }
                }
                // LEFT JOY & RIGHT JOY
                for (auto i = 0; i < GLFW_GAMEPAD_AXIS_LAST - 1; i++) {
                    auto v = gs.axes[i];
                    j.axes[i] = std::abs(v) < 0.08f ? 0.f : v;
                }
                // LT & RT
                for (auto i = GLFW_GAMEPAD_AXIS_LAST - 1; i <= GLFW_GAMEPAD_AXIS_LAST; i++) {
                    auto v = gs.axes[i];
                    j.axes[i] = v < -0.9f ? -1.f : v;
                }
                // LT -> L2, RT -> R2
                if (j.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] > -0.5f) {
                    j.btns[GLFW_GAMEPAD_BUTTON_LEFT_THUMB].Press();
                }
                else {
                    j.btns[GLFW_GAMEPAD_BUTTON_LEFT_THUMB].Release();
                }
                if (j.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] > -0.5f) {
                    j.btns[GLFW_GAMEPAD_BUTTON_RIGHT_THUMB].Press();
                }
                else {
                    j.btns[GLFW_GAMEPAD_BUTTON_RIGHT_THUMB].Release();
                }
            }
            else {
                j.ClearValues();
            }
        }

		// Combine the joystick states into joy.
		if (joys.len) {

			// ABXY SELECT START ....
			for (auto i = 0; i <= GLFW_GAMEPAD_BUTTON_LAST; i++) {
				auto& jb = joy.btns[i];

				bool pressed = false;
				for (int32_t k = 0; k < joys.len; ++k) {
					if (joys[k].btns[i]) {
						pressed = true;
						break;
					}
				}

				if (jb && !pressed) {
					jb.Release();
				}
				else if (!jb && pressed) {
					jb.Press();
				}
			}
			// LEFT JOY & RIGHT JOY & LT & RT
			for (auto i = 0; i <= GLFW_GAMEPAD_AXIS_LAST; i++) {
				float maxVal{};
				for (int32_t k = 0; k < joys.len; ++k) {
					auto& v = joys[k].axes[i];
					if (std::abs(v) > std::abs(maxVal)) {
						maxVal = v;
					}
				}
				joy.axes[i] = maxVal;
			}
		}
		else {
			joy.ClearValues();
		}

		// timeout
		for (int32_t i = 0; i < 4; ++i) {
			if (time < wheelTimeouts[i]) {
				mouse[GLFW_MOUSE_BUTTON_LAST + 1 + i].Press();
			}
			else {
				mouse[GLFW_MOUSE_BUTTON_LAST + 1 + i].Release();
			}
		}
	}



	int32_t GameBase::Run() {
		running = true;
		sound.Init();

#ifdef WIN32
		SetConsoleOutputCP(CP_UTF8);
		timeBeginPeriod(1);
		timerPeriodActive = true;
		eventForDelay = CreateEventW(nullptr, FALSE, FALSE, nullptr);
#endif

		ResetPlatformTime();
		for (auto& o : keyboard) o.globalTime = &time;
		for (auto& o : mouse) o.globalTime = &time;
		joy.Init(&time);

		auto currDir = std::filesystem::absolute("./").u8string();
		rootPath = ToSearchPath((std::string&)currDir);
		searchPaths.clear();
		searchPaths.push_back(rootPath);

		uiGrid.Init(64, 128);	// 8k

		Init();	// Call the user-provided function.

		SystemWindowCallbacks callbacks;
		callbacks.focus = [this](bool focused_) {
			focused = focused_;
			if (!focused) SetUIKeyboardHandler({});
			OnFocus(focused);
		};
		callbacks.resize = [this](int width, int height) {
			pendingWidth = width;
			pendingHeight = height;
			pendingResize = true;
			minimized = width == 0 || height == 0;
			isResizing = true;
		};
		callbacks.key = [this](int key, int, int action, int mods) {
			if (key == GLFW_KEY_ENTER && action == GLFW_PRESS && (mods & GLFW_MOD_ALT)) {
				if (isFullScreen) SetWindowMode();
				else SetBorderlessMode();
				OnResize(true);
				return;
			}
			HandleKey(key, action, mods);
		};
		callbacks.keyRepeat = [this](int key, int, int mods) { HandleKey(key, GLFW_REPEAT, mods); };
		callbacks.character = [this](char32_t c) { HandleChar(c); };
		callbacks.mouseButton = [this](int button, int action, int) {
			if (action == GLFW_RELEASE) HandleMouseButtonReleased(button);
			else if (action == GLFW_PRESS) HandleMouseButtonPressed(button);
		};
		callbacks.mouseMove = [this](double x, double y) {
			HandleMouseMove(XY{float(x) - windowSize.x * 0.5f, windowSize.y * 0.5f - float(y)});
		};
		callbacks.wheel = [this](double x, double y) { HandleMouseWheel(x, y); };
		callbacks.refresh = [this] {
			ApplyPendingWindowResize();
			if (rendererReady && !inLoop && !minimized) Loop(true);
		};
		callbacks.deviceChange = [] { GamepadDeviceChanged(); };

		wnd = new SystemWindow();
		SystemWindowDesc desc;
		desc.width = (int)windowSize.x;
		desc.height = (int)windowSize.y;
		desc.minWidth = (int)minSize.x;
		desc.minHeight = (int)minSize.y;
		desc.title = title;
		desc.visible = !hiddenWindow;
		desc.disableIME = imeDisabled;
		if (!wnd->Create(desc, std::move(callbacks))) {
			delete wnd;
			wnd = {};
			return __LINE__;
		}
		// SystemWindow creation suppresses callbacks, including the initial focus event.
		focused = wnd->Focused();
		callbacksReady = true;
		if (imeDisabled) DisablePlatformIME();
		if (autoFullScreen) SetFullScreenMode();

		auto client = wnd->ClientSize();
		if (client.width <= 0 || client.height <= 0) return __LINE__;
		windowSize = { (float)client.width, (float)client.height };
		ResizeCalc();
#if XX_DX_VERSION == 12
		outputConfig.clearColor = clearColor;
#endif
		if (!DXInit(wnd->NativeHandle(), client.width, client.height, outputConfig)) {
			printf("%s initialization failed\n", DXName);
			return __LINE__;
		}
		rendererReady = true;
		auto shutdown = MakeScopeGuard([this] {
			rendererReady = false;
			DXShutdown();
		});
		DXSetScissorEnabled(false);
		GLViewport();
		GLBlendFunc();

		if (!GamepadInit(wnd->NativeHandle())) {
			printf("GamepadInit warning: %s\n", GamepadDiagnostics());
		}
		for (auto jid = GLFW_JOYSTICK_1; jid <= GLFW_JOYSTICK_LAST; ++jid) {
			if (GamepadPresent(jid)) HandleJoystickConnected(jid);
		}

		// Initialize embedded resources.
		embed.png_numbers = LoadGLTexture(embeds::png::numbers);
		RGBA8 white = RGBA8_White;
		uiTextInputRect = MakeShared<GLTexture>(LoadGLTexture(&white, 1, 1, GL_RGBA));
		uiColorPickerFrames = GetColorPickerFrames();

		// init shaders
		shaderQuad.Init();
		shaderQuadLight.Init();
		shaderSpine.Init();
		shaderTexVert.Init();
		shaderLine.Init();
		shaderNumbers.Init();
		shaderQuadOutline.Init();
		shaderQuadGray.Init();
		shaderQuadEx.Init();
		shaderHPBar.Init();
		shaderTiled.Init();

		DXPresent();
		GLInit();	// Call the user-provided function.
		time = (float)PlatformTime();
		delta = 0.001f;

		while (running && wnd && !wnd->ShouldClose()) {
			isResizing = false;
			wnd->PollEvents();
			ApplyPendingWindowResize();
			if (!wnd->Minimized()) Loop(false);
		}

		OnExit();
		return EXIT_SUCCESS;
	}

    void GameBase::ApplyPendingWindowResize() {
        if (!pendingResize) return;
        pendingResize = false;
        if (pendingWidth <= 0 || pendingHeight <= 0) {
            minimized = true;
            return;
        }
        minimized = false;
        windowSize = { (float)pendingWidth, (float)pendingHeight };
        ResizeCalc();
        if (rendererReady) DXResize(pendingWidth, pendingHeight);
        GLViewport();
        OnResize(false);
        if (console) console->OnResize();
    }

	void GameBase::Loop(bool fromEvent) {
        static unsigned loopCount{};
        auto traceLoop = loopCount < 3;
        if (traceLoop) {
            XX_LOG_ERROR_TRACE(std::format("TRACE Loop enter #{} fromEvent={} minimized={} rendererReady={} window={}x{}",
                loopCount + 1, fromEvent ? 1 : 0, minimized ? 1 : 0, rendererReady ? 1 : 0,
                static_cast<int>(windowSize.x), static_cast<int>(windowSize.y)));
        }
        ++loopCount;
        if (inLoop || minimized || !rendererReady) return;
        inLoop = true;
        DXRefreshOutput();
        GLClear(clearColor);
        GLBlendFunc();

        drawVerts = {};
        drawCall = {};

        BaseUpdate();
        Update();
        if (console) console->Update();
        UpdateUILayout();
        Draw();
        if (console) console->Draw();       // in-game console, above the scene
        SetMousePointerVisible(!uiCursor.tex);
        if (uiCursor.tex) {
            Quad().DrawFrame(uiCursor, mousePos, scale);
        }
        ShaderEnd();
        if (traceLoop) {
            XX_LOG_ERROR_TRACE(std::format("TRACE Loop after ShaderEnd drawCall={} drawVerts={} shader={}",
                drawCall, drawVerts, reinterpret_cast<std::uintptr_t>(shader)));
        }
        ExecuteDelayUpdates();

        drawFPSTimePool += delta;
        ++drawFPS;
        if (drawFPSTimePool >= 1.f) {
            Stat();
            drawFPSTimePool = {};
            drawFPS = {};
        }

        DXPresent();
        if (!fromEvent) Delay();

        auto newTime = (float)PlatformTime();
        delta = newTime - time;
        time = newTime;
        inLoop = false;
	}

}
