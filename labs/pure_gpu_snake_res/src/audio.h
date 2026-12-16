#pragma once

#include <cstdint>
#include <memory>

namespace snake {

class Audio {
public:
    explicit Audio(bool silent = false);
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;
    void play(std::uint32_t events);
    void setMuted(bool muted);
    void setVolume(std::uint32_t percent);
    void setMusicVolume(std::uint32_t percent);
    void startMusic();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    friend void smokeAudio();
};

void smokeAudio();

} // namespace snake
