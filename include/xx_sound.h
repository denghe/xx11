#pragma once
#include "xx_ptr.h"
#include "xx_queue.h"
#include <soloud.h>
#include <soloud_wav.h>

namespace xx {
	struct Sound {
		Shared<SoLoud::Soloud> soloud;
		// Maximum concurrent playbacks per file; the overall voice limit is MAX_ACTIVE_VOICE_COUNT.
		int32_t playConcurrentCount{ 16 };
		// May need to be cleared when a SoLoud::Wav is released.
		std::unordered_map<SoLoud::Wav*, Queue<SoLoud::handle>> playingWavs;
		struct {
			SoLoud::handle h{};
			Weak<SoLoud::Wav> w;
			float volume{};
			float pan{};
			float speed{};
			bool loop{};
		} bgm;

		void Init();
		// Check for changes to the default device and reinitialize automatically.
		// Return a nonzero value if reinitialization occurred.
		int32_t Update();

		// for audio
		// Play with a limit on concurrent instances.
		SoLoud::handle Play(SoLoud::Wav* w, float volume = 1.f, float pan = 0.f, float speed = 1.f);
		SoLoud::handle PlayDirect(SoLoud::Wav* w, float volume = 1.f, float pan = 0.f, float speed = 1.f);
		void Stop(SoLoud::handle const& h);
		void StopAll(bool _includeBGM = true);

		// for background music
		SoLoud::handle PlayBGM(SoLoud::Wav* w, float volume = 1.f, float pan = 0.f, float speed = 1.f, bool loop = true);
		void StopBGM();
		void SetBGMVolume(float v);

		// Wrappers for SoLoud functions.
		void SetPauseAll(bool b);
		unsigned int GetActiveVoiceCount();
	};

}
