#pragma once

#include <cstdint>
#include <memory>
#include "game.h"

namespace snake {

class Audio {
public:
    // Construction starts synthesis. Finish setup on the main thread before playback.
    Audio();
    void initialize(bool silent = false);
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;
    // Pan ranges from -1 (left) through 0 (center) to 1 (right).
    void play(std::uint32_t events, float pan = 0);
    void play(const SoundEvents& sounds);
    void setMuted(bool muted);
    void setVolume(std::uint32_t percent);
    void setMusicVolume(std::uint32_t percent);
    void setMusicLevel(std::uint32_t level);
    void updateMusicFade(std::uint32_t deltaMs);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    friend void smokeAudio();
};

void smokeAudio();

} // namespace snake
