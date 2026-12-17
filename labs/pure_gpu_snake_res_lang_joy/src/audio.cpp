#include "pch.h"
#include "audio.h"
#include "music.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace snake {
namespace {
using soundtrack::sampleRate;
using soundtrack::trackCount;
using Samples = std::vector<std::int16_t>;
struct Note {
    float hz, endHz, seconds, gain;
    float noise = 0;
};

Samples synth(std::initializer_list<Note> notes) {
    Samples result;
    uint random = 0x51a7e;
    double phase = 0;
    for (const auto& note : notes) {
        const uint count = static_cast<uint>(note.seconds * sampleRate);
        for (uint i = 0; i < count; ++i) {
            const float t = float(i) / sampleRate;
            const float progress = float(i) / std::max(count - 1, 1u);
            const float hz = note.hz + (note.endHz - note.hz) * progress;
            phase += 2 * std::numbers::pi * hz / sampleRate;
            random = random * 1664525u + 1013904223u;
            const float noise = float(random >> 8) / 8388607.5f - 1;
            // A soft attack and release prevent clicks. A small second harmonic
            // gives the tones a retro character without a harsh square wave.
            const float envelope = std::min(t / 0.004f, 1.0f) *
                std::min((note.seconds - t) / 0.014f, 1.0f) * (1 - progress * 0.45f);
            const double tone = (std::sin(phase) + 0.18 * std::sin(2 * phase)) / 1.18;
            const double value = (tone * (1 - note.noise) + noise * note.noise) * envelope * note.gain;
            result.push_back(static_cast<std::int16_t>(std::clamp(value, -0.95, 0.95) * 32767));
        }
    }
    return result;
}

std::array<Samples, SOUND_COUNT> makeBank() {
    // Higher tiers compress the attack rhythm and extend the final flourish.
    // Slot 3 plays for both white apples and edible skin. Slot 7 plays for green.
    return {
        synth({{392, 392, .08f, .26f}, {523.25f, 523.25f, .08f, .26f}, {783.99f, 880, .17f, .27f}}),
        synth({{150, 100, .025f, .045f, .18f}}),
        synth({{420, 620, .045f, .10f}}),
        synth({{392, 523.25f, .065f, .23f}, {659.25f, 659.25f, .075f, .19f}}),
        synth({{659.25f, 659.25f, .07f, .26f}, {783.99f, 783.99f, .07f, .26f},
               {1046.5f, 1046.5f, .07f, .26f}, {1568, 1568, .17f, .22f}}),
        synth({{170, 510, .14f, .25f, .55f}, {523.25f, 783.99f, .09f, .24f, .15f},
               {1046.5f, 1046.5f, .09f, .24f}, {1568, 1760, .20f, .22f}}),
        synth({{280, 560, .045f, .12f, .50f}, {720, 1080, .08f, .12f, .30f}}),
        // Green: a springy major triad.
        synth({{493.88f, 523.25f, .055f, .24f}, {659.25f, 659.25f, .055f, .22f},
               {783.99f, 830.61f, .082f, .19f}}),
        synth({{660, 660, .075f, .18f}, {440, 440, .13f, .17f}}),
        synth({{440, 440, .06f, .18f}, {660, 660, .12f, .19f}}),
        synth({{620, 460, .06f, .20f}, {380, 260, .12f, .18f}}),
        synth({{160, 70, .15f, .30f, .65f}, {392, 294, .13f, .24f},
               {261.63f, 196, .15f, .23f}, {196, 65, .30f, .22f, .12f}}),
        synth({{310, 160, .055f, .23f, .5f}, {210, 115, .085f, .20f, .4f}}),
        // Blue: climb through the octave.
        synth({{523.25f, 587.33f, .046f, .25f}, {659.25f, 659.25f, .046f, .23f},
               {783.99f, 783.99f, .046f, .22f}, {1046.5f, 1046.5f, .09f, .20f}}),
        // Purple: a faster ascent with a lifted ninth.
        synth({{587.33f, 659.25f, .040f, .25f}, {783.99f, 783.99f, .040f, .23f},
               {987.77f, 987.77f, .040f, .22f}, {1174.66f, 1174.66f, .040f, .21f},
               {1318.51f, 1318.51f, .105f, .19f}}),
        // Orange: leap up, dip back, then resolve above the octave.
        synth({{659.25f, 783.99f, .035f, .26f}, {987.77f, 987.77f, .035f, .24f},
               {1174.66f, 1174.66f, .035f, .23f}, {1567.98f, 1567.98f, .035f, .20f},
               {1174.66f, 1174.66f, .035f, .22f}, {1567.98f, 1760, .125f, .19f}}),
        // Red: a double run with a high C finish.
        synth({{783.99f, 880, .030f, .26f}, {1046.5f, 1046.5f, .030f, .24f},
               {1318.51f, 1318.51f, .030f, .22f}, {1567.98f, 1567.98f, .030f, .21f},
               {1046.5f, 1174.66f, .030f, .24f}, {1318.51f, 1318.51f, .030f, .22f},
               {1567.98f, 1760, .044f, .21f}, {2093, 2093, .145f, .17f}})
    };
}

uint selectSounds(uint events) {
    events &= SOUND_ALL;
    if (events & SOUND_LOST) return SOUND_LOST;
    if (events & SOUND_RESET) return SOUND_RESET;
    if (events & SOUND_PAUSE) return SOUND_PAUSE;
    // Preserve the pickup melody when a bonus or shed lands on the same tick.
    if (events & SOUND_SHED) events &= ~(SOUND_BONUS | SOUND_RIPEN);
    if (events & ~(SOUND_MOVE | SOUND_TURN)) events &= ~(SOUND_MOVE | SOUND_TURN);
    else if (events & SOUND_TURN) events &= ~SOUND_MOVE;
    return events;
}

std::array<float, 2> panGains(float pan) {
    pan = std::isfinite(pan) ? std::clamp(pan, -1.0f, 1.0f) : 0.0f;
    // Equal power keeps a moving mono effect at a consistent stereo energy.
    return {std::sqrt((1 - pan) * .5f), std::sqrt((1 + pan) * .5f)};
}
} // namespace

struct Audio::Impl {
    std::array<Samples, SOUND_COUNT> bank;
    std::array<Samples, trackCount> music;
    uint track = trackCount, targetTrack = trackCount;
    IXAudio2SourceVoice* musicVoices[2]{};
    uint activeMusicVoice = 0, fadeMs = 0;
    std::array<IXAudio2SourceVoice*, SOUND_COUNT> voices{};
    IXAudio2SubmixVoice* effectsBus = nullptr;
    IXAudio2SourceVoice* musicVoice = nullptr;
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    bool apartment = false, muted = false, silent = false;
    uint submitted = 0, volume = 100, musicVolume = DEFAULT_MUSIC_VOLUME;

    std::atomic<uint> nextTrack{0};
    std::once_flag failure;
    std::exception_ptr synthesisError;
    // Destroy workers first if window or GPU setup throws during synthesis.
    std::vector<std::jthread> workers;

    void synthesize() {
        for (;;) {
            const uint i = nextTrack.fetch_add(1, std::memory_order_relaxed);
            if (i >= trackCount) return;
            music[i] = soundtrack::render(i);
        }
    }

    void startMusic() {
        const uint processors = std::thread::hardware_concurrency();
        const uint count = processors > 1 ? processors - 1 : 1;
        workers.reserve(count);
        for (uint i = 0; i < count; ++i) {
            try {
                workers.emplace_back([this] {
                    try {
                        synthesize();
                    } catch (...) {
                        std::call_once(failure, [this] { synthesisError = std::current_exception(); });
                    }
                });
            } catch (const std::system_error&) {
                // Existing workers can drain the queue even if thread creation fails.
                if (workers.empty()) synthesize();
                break;
            }
        }
    }

    ~Impl() {
        release();
        if (apartment) CoUninitialize();
    }

    void release() {
        for (auto*& voice : musicVoices) if (voice) voice->DestroyVoice();
        musicVoices[0] = musicVoices[1] = nullptr;
        musicVoice = nullptr;
        track = targetTrack = trackCount;
        for (auto& voice : voices) {
            if (voice) voice->DestroyVoice();
            voice = nullptr;
        }
        if (effectsBus) effectsBus->DestroyVoice();
        effectsBus = nullptr;
        if (master) master->DestroyVoice();
        master = nullptr;
        if (engine) engine->Release();
        engine = nullptr;
    }

    void initialize(bool forceSilent) {
        bank = makeBank();
        // A private desktop isolates windows but shares the audio endpoint.
        // Tests always force the mastering voice to zero before any source starts.
        silent = forceSilent || GetEnvironmentVariableW(L"XX11_SILENT_DESKTOP", nullptr, 0) != 0;
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        apartment = SUCCEEDED(com);
        HRESULT hr = (apartment || com == RPC_E_CHANGED_MODE) ? XAudio2Create(&engine) : com;
        if (SUCCEEDED(hr)) hr = engine->CreateMasteringVoice(&master);
        if (SUCCEEDED(hr)) hr = master->SetVolume(silent ? 0.0f : 0.6f);
        if (SUCCEEDED(hr)) hr = engine->CreateSubmixVoice(&effectsBus, 2, sampleRate);
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 1;
        format.nSamplesPerSec = sampleRate;
        format.wBitsPerSample = 16;
        format.nBlockAlign = 2;
        format.nAvgBytesPerSec = sampleRate * format.nBlockAlign;
        XAUDIO2_SEND_DESCRIPTOR send{0, effectsBus};
        XAUDIO2_VOICE_SENDS sends{1, &send};
        for (auto& voice : voices) {
            if (FAILED(hr)) break;
            hr = engine->CreateSourceVoice(&voice, &format, 0, XAUDIO2_DEFAULT_FREQ_RATIO, nullptr, &sends);
        }
        format.nChannels = soundtrack::channels;
        format.nBlockAlign = format.nChannels * sizeof(std::int16_t);
        format.nAvgBytesPerSec = sampleRate * format.nBlockAlign;
        for (auto*& voice : musicVoices) {
            if (SUCCEEDED(hr)) hr = engine->CreateSourceVoice(&voice, &format);
        }
        musicVoice = musicVoices[0];
        if (SUCCEEDED(hr)) hr = musicVoices[0]->SetVolume(musicVolume / 100.0f);
        if (SUCCEEDED(hr)) hr = musicVoices[1]->SetVolume(0);
        if (FAILED(hr)) {
            std::fprintf(stderr, "Sound unavailable (0x%08X); continuing without audio.\n", static_cast<uint>(hr));
            release();
        }
    }
};

Audio::Audio() : impl(std::make_unique<Impl>()) { impl->startMusic(); }
Audio::~Audio() = default;

void Audio::initialize(bool silent) {
    impl->initialize(silent);
    impl->workers.clear();
    if (impl->synthesisError) std::rethrow_exception(impl->synthesisError);
}

void Audio::setMuted(bool muted) {
    if (muted == impl->muted) return;
    impl->muted = muted;
    if (muted) for (auto* voice : impl->voices) if (voice) {
        voice->Stop();
        voice->FlushSourceBuffers();
    }
    if (impl->track < trackCount) {
        HRESULT musicResult = S_OK;
        for (auto* voice : impl->musicVoices) if (voice) musicResult = muted ? voice->Stop() : voice->Start();
        if (FAILED(musicResult)) {
        std::fputs("Cannot toggle background music; disabling audio.\n", stderr);
            impl->release();
        }
    }
}

void Audio::setVolume(uint percent) {
    percent = std::min(percent, uint(EFFECTS_VOLUME_MAX));
    if (percent == impl->volume) return;
    impl->volume = percent;
    if (impl->effectsBus && FAILED(impl->effectsBus->SetVolume(percent / 100.0f))) {
        std::fputs("Cannot adjust sound volume; disabling audio.\n", stderr);
        impl->release();
    }
}

void Audio::setMusicVolume(uint percent) {
    percent = std::min(percent, uint(VOLUME_MAX));
    if (percent == impl->musicVolume) return;
    impl->musicVolume = percent;
    if (impl->musicVoices[0] && (FAILED(impl->musicVoices[0]->SetVolume(percent / 100.0f)) || FAILED(impl->musicVoices[1]->SetVolume(percent / 100.0f)))) {
        std::fputs("Cannot adjust music volume; disabling audio.\n", stderr);
        impl->release();
    }
}

void Audio::setMusicLevel(uint level) {
    uint selected = level <= 5 ? level - 1 : std::min(5 + (level - 6) / 5, trackCount - 1);
    if (!impl->musicVoices[0] || selected >= trackCount || selected == impl->targetTrack) return;
    const uint next = impl->activeMusicVoice ^ 1u;
    auto* voice = impl->musicVoices[next];
    auto& samples = impl->music[selected];
    XAUDIO2_BUFFER buffer{};
    buffer.AudioBytes = static_cast<UINT32>(samples.size() * sizeof(samples[0]));
    buffer.pAudioData = reinterpret_cast<const BYTE*>(samples.data());
    buffer.pContext = samples.data();
    buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
    if (FAILED(voice->Stop()) || FAILED(voice->FlushSourceBuffers()) ||
        FAILED(voice->SetVolume(0)) || FAILED(voice->SubmitSourceBuffer(&buffer)) ||
        (!impl->muted && FAILED(voice->Start()))) {
        std::fputs("Cannot switch background music; disabling audio.\n", stderr);
        impl->release();
        return;
    }
    if (impl->track == trackCount) {
        voice->SetVolume(impl->musicVolume / 100.0f);
        impl->activeMusicVoice = next;
        impl->musicVoice = voice;
        impl->track = impl->targetTrack = selected;
        return;
    }
    impl->targetTrack = selected;
    impl->fadeMs = 1;
}

void Audio::updateMusicFade(uint deltaMs) {
    if (impl->fadeMs == 0 || impl->targetTrack == impl->track) return;
    impl->fadeMs = std::min(400u, impl->fadeMs + deltaMs);
    const float t = impl->fadeMs / 400.0f;
    auto* oldVoice = impl->musicVoices[impl->activeMusicVoice];
    auto* newVoice = impl->musicVoices[impl->activeMusicVoice ^ 1u];
    oldVoice->SetVolume((1 - t) * impl->musicVolume / 100.0f);
    newVoice->SetVolume(t * impl->musicVolume / 100.0f);
    if (t >= 1) {
        oldVoice->Stop();
        oldVoice->FlushSourceBuffers();
        impl->activeMusicVoice ^= 1u;
        impl->musicVoice = newVoice;
        impl->track = impl->targetTrack;
        impl->fadeMs = 0;
    }
}

void Audio::play(uint events, float pan) {
    SoundEvents sounds;
    sounds.events = events;
    std::fill(std::begin(sounds.pans), std::end(sounds.pans), pan);
    play(sounds);
}

void Audio::play(const SoundEvents& sounds) {
    if (!impl->engine || impl->muted || !impl->volume) return;
    const uint events = selectSounds(sounds.events);
    for (uint i = 0; i < SOUND_COUNT; ++i) {
        if (!(events & (1u << i))) continue;
        for (auto* voice : impl->voices) {
            XAUDIO2_VOICE_STATE state{};
            voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (state.BuffersQueued) continue;
            const auto& samples = impl->bank[i];
            XAUDIO2_BUFFER buffer{};
            buffer.Flags = XAUDIO2_END_OF_STREAM;
            buffer.AudioBytes = static_cast<UINT32>(samples.size() * sizeof(samples[0]));
            buffer.pAudioData = reinterpret_cast<const BYTE*>(samples.data());
            const auto gains = panGains(sounds.pans[i]);
            // Raise the shed flourish a semitone per evolution. Reset pooled voices on every play.
            const float ratio = (1u << i) == SOUND_SHED ?
                std::exp2(float(std::clamp(sounds.shedLevel, 2u, 10u) - 2) / 12.0f) : 1.0f;
            if (FAILED(voice->SetFrequencyRatio(ratio)) ||
                FAILED(voice->SetOutputMatrix(impl->effectsBus, 1, 2, gains.data())) ||
                FAILED(voice->SubmitSourceBuffer(&buffer)) || FAILED(voice->Start())) {
                std::fputs("Sound playback failed; disabling audio.\n", stderr);
                impl->release();
                return;
            }
            ++impl->submitted;
            break;
        }
    }
}

void smokeAudio() {
    auto require = [](bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    Audio audio;
    audio.initialize(true);
    for (uint track = 0; track < trackCount; ++track) {
        const auto& music = audio.impl->music[track];
        constexpr uint channels = soundtrack::channels;
        const uint barSamples = channels * soundtrack::barFrames(track);
        require(music.size() == soundtrack::bars * barSamples && !music[0] && !music[1] &&
                !music[music.size()-2] && !music.back(), "Music length or loop boundary is invalid");
        double musicEnergy = 0, stereoEnergy = 0;
        for (uint bar = 0; bar < soundtrack::bars; ++bar) {
            double energy = 0;
            for (uint i = bar * barSamples; i < (bar + 1) * barSamples; ++i) {
                const int sample = music[i];
                require(std::abs(sample) < 16000, "Music clips or exceeds the volume budget");
                if (i >= channels) require(std::abs(sample - music[i - channels]) < 6000,
                                           "Music contains a discontinuity");
                if (i % channels) {
                    const double side = sample - music[i-1];
                    stereoEnergy += side * side;
                }
                energy += double(sample) * sample;
            }
            require(std::sqrt(energy / barSamples) > 300, "Music contains an empty bar");
            musicEnergy += energy;
        }
        require(stereoEnergy > .001 * musicEnergy, "Music has no stereo separation");
        require(std::sqrt(musicEnergy / music.size()) < 5000, "Music is too loud relative to effects");
    }
    for (const auto& samples : audio.impl->bank) {
        require(samples.size() >= sampleRate / 50 && samples.size() <= sampleRate,
                "Sound duration is outside the effect budget");
        double energy = 0;
        for (auto value : samples) {
            require(std::abs(int(value)) < 16000, "Sound clips or exceeds the volume budget");
            energy += double(value) * value;
        }
        require(samples.front() == 0 && std::abs(int(samples.back())) < 100 &&
                std::sqrt(energy / samples.size()) > 100, "Silent effect or discontinuous envelope");
    }
    size_t previousLength = 0;
    double previousPitch = 0;
    for (uint level = WHITE; level <= RED; ++level) {
        const auto& cue = audio.impl->bank[AppleIndex(level)];
        uint crossings = 0;
        for (size_t i = 1; i < cue.size(); ++i)
            if (cue[i - 1] <= 0 && cue[i] > 0) ++crossings;
        double pitch = double(crossings) * sampleRate / cue.size();
        require(cue.size() > previousLength && pitch > previousPitch, "Pickup progression lost its lift");
        previousLength = cue.size();
        previousPitch = pitch;
    }
    require(selectSounds(SOUND_APPLE | SOUND_BONUS | SOUND_SHED | SOUND_MOVE) == (SOUND_SHED | SOUND_APPLE) &&
            selectSounds(SOUND_APPLE | SOUND_BONUS) == (SOUND_APPLE | SOUND_BONUS) &&
            selectSounds(SOUND_LOST | SOUND_MOVE) == SOUND_LOST &&
            selectSounds(SOUND_TURN | SOUND_MOVE) == SOUND_TURN,
            "Overlapping sound priority failed");
    for (float pan : {-2.0f, -1.0f, -.5f, 0.0f, .5f, 1.0f, 2.0f,
                      std::numeric_limits<float>::quiet_NaN()}) {
        const auto gains = panGains(pan);
        require(std::isfinite(gains[0]) && std::isfinite(gains[1]) &&
                std::abs(gains[0] * gains[0] + gains[1] * gains[1] - 1) < .001f,
                "Stereo panning changed the effect energy or produced invalid gains");
        if (pan <= -1) require(gains[0] == 1 && gains[1] == 0, "Left pan failed");
        if (pan >= 1) require(gains[0] == 0 && gains[1] == 1, "Right pan failed");
        if (!pan || !std::isfinite(pan)) require(gains[0] == gains[1], "Centered pan failed");
    }
    if (audio.impl->engine) {
        float volume = 1;
        audio.impl->master->GetVolume(&volume);
        require(audio.impl->silent && volume == 0, "Audio test must never reach speakers");
        float effectsGain = 0, musicGain = 0;
        audio.impl->musicVoice->GetVolume(&musicGain);
        require(std::abs(musicGain - DEFAULT_MUSIC_VOLUME / 100.0f) < .001f,
                "Initial music gain differs from the slider default");
        for (uint percent : {0u, 35u, 200u, 250u, 100u}) {
            audio.setVolume(percent);
            audio.impl->master->GetVolume(&volume);
            audio.impl->effectsBus->GetVolume(&effectsGain);
            audio.impl->musicVoice->GetVolume(&musicGain);
            require(volume == 0 && audio.impl->volume == std::min(percent, uint(EFFECTS_VOLUME_MAX)),
                    "Volume range or silent test isolation failed");
            require(std::abs(effectsGain - std::min(percent, uint(EFFECTS_VOLUME_MAX)) / 100.0f) < .001f &&
                    std::abs(musicGain - DEFAULT_MUSIC_VOLUME / 100.0f) < .001f,
                    "Effects volume changed music gain");
            if (!percent) {
                audio.play(SOUND_APPLE);
                require(!audio.impl->submitted, "Zero volume queued an effect");
            }
        }
        for (uint percent : {0u, 25u, 100u, 200u, uint(DEFAULT_MUSIC_VOLUME)}) {
            audio.setMusicVolume(percent);
            audio.impl->master->GetVolume(&volume);
            audio.impl->effectsBus->GetVolume(&effectsGain);
            audio.impl->musicVoice->GetVolume(&musicGain);
            require(volume == 0 && audio.impl->musicVolume == std::min(percent, 100u) &&
                    std::abs(musicGain - std::min(percent, 100u) / 100.0f) < .001f && effectsGain == 1,
                    "Music volume range, effects independence or test isolation failed");
        }
        // Stop processing so matrix updates are visible synchronously and
        // short effects cannot finish before their routing is inspected.
        audio.impl->engine->StopEngine();
        for (float pan : {-1.0f, 1.0f, 0.0f}) {
            audio.play(SOUND_APPLE, pan);
            require(audio.impl->engine != nullptr, "Panned playback disabled audio");
            float matrix[2]{};
            audio.impl->voices[0]->GetOutputMatrix(audio.impl->effectsBus, 1, 2, matrix);
            const auto expected = panGains(pan);
            require(std::abs(matrix[0] - expected[0]) < .001f &&
                    std::abs(matrix[1] - expected[1]) < .001f,
                    "Source voice did not apply or reset its stereo pan");
            audio.setMuted(true);
            audio.setMuted(false);
        }
        float shedPitch = 0;
        for (uint level = 2; level <= 10; ++level) {
            SoundEvents evolution;
            evolution.events = SOUND_SHED;
            evolution.shedLevel = level;
            audio.play(evolution);
            float pitch = 0;
            audio.impl->voices[0]->GetFrequencyRatio(&pitch);
            require(pitch > shedPitch, "Evolution pitch did not increase");
            shedPitch = pitch;
            audio.setMuted(true);
            audio.setMuted(false);
        }
        SoundEvents separated;
        separated.events = SOUND_APPLE | SOUND_RIPEN;
        separated.pans[3] = -1;
        separated.pans[6] = 1;
        audio.play(separated);
        require(audio.impl->engine != nullptr, "Independent event panning disabled audio");
        for (uint i = 0; i < 2; ++i) {
            float matrix[2]{};
            audio.impl->voices[i]->GetOutputMatrix(audio.impl->effectsBus, 1, 2, matrix);
            require(matrix[i] == 1 && matrix[1 - i] == 0,
                    "Simultaneous effects did not retain independent pans");
        }
        audio.setMuted(true);
        audio.setMuted(false);
        audio.impl->submitted = 0;
        require(SUCCEEDED(audio.impl->engine->StartEngine()), "Cannot restart audio processing");
        // A short excerpt exercises the production loop submission in a bounded
        // test. The full arrangements were checked above.
        constexpr uint excerptFrames = sampleRate / 10;
        audio.impl->music[0].resize(soundtrack::channels * excerptFrames);
        audio.setMuted(true);
        audio.setMusicLevel(1);
        audio.setMusicLevel(1);
        XAUDIO2_VOICE_STATE musicState{};
        audio.impl->musicVoice->GetState(&musicState);
        require(musicState.BuffersQueued == 1 && musicState.SamplesPlayed == 0,
                "Muted startup played music or queued the loop twice");
        audio.setMuted(false);
        const auto musicDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        do {
            Sleep(10);
            audio.impl->musicVoice->GetState(&musicState);
        } while (musicState.SamplesPlayed <= 3 * excerptFrames &&
                 std::chrono::steady_clock::now() < musicDeadline);
        require(musicState.BuffersQueued == 1 && musicState.SamplesPlayed > 3 * excerptFrames,
                "Background music did not continue across loop boundaries");
        audio.setMuted(true);
        Sleep(40);
        audio.impl->musicVoice->GetState(&musicState);
        const auto pausedSample = musicState.SamplesPlayed;
        Sleep(40);
        audio.impl->musicVoice->GetState(&musicState);
        require(musicState.BuffersQueued == 1 && musicState.SamplesPlayed == pausedSample,
                "Mute did not pause the music cursor");
        audio.setMusicVolume(0);
        audio.setMuted(false);
        Sleep(40);
        audio.impl->musicVoice->GetState(&musicState);
        require(musicState.BuffersQueued == 1 && musicState.SamplesPlayed > pausedSample,
                "Unmute restarted or discarded the music loop");
        for (uint level : {2u, 3u, 4u, 5u, 6u, 5u, 50u, 96u, 100u, 1u}) {
            audio.setMuted(level == 3);
            audio.setMusicLevel(level);
            audio.setMusicLevel(level);
            for (uint fade = 0; fade < 450; fade += 25) audio.updateMusicFade(25);
            require(audio.impl->musicVoice != nullptr, "Music switch disabled audio");
            Sleep(20);
            audio.impl->musicVoice->GetState(&musicState);
            const uint expected = level <= 5 ? level - 1 : std::min(5 + (level - 6) / 5, trackCount - 1);
            require(musicState.BuffersQueued == 1 && audio.impl->track == expected &&
                    (audio.impl->muted || musicState.pCurrentBufferContext == audio.impl->music[expected].data()),
                    "Level change selected the wrong loop");
        }
        audio.setMusicVolume(DEFAULT_MUSIC_VOLUME);
        for (uint i = 0; i < SOUND_COUNT; ++i) audio.play(1u << i);
        require(audio.impl->submitted == SOUND_COUNT, "Not every sound reached XAudio2");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        bool queued = true;
        while (queued && std::chrono::steady_clock::now() < deadline) {
            queued = false;
            for (auto* voice : audio.impl->voices) {
                XAUDIO2_VOICE_STATE state{};
                voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
                queued |= state.BuffersQueued != 0;
            }
            if (queued) Sleep(10);
        }
        require(!queued, "XAudio2 did not finish the silent effects");
        audio.play(SOUND_LOST);
        audio.setMuted(true);
        const auto submitted = audio.impl->submitted;
        audio.play(SOUND_APPLE);
        require(audio.impl->submitted == submitted, "Muted sound was queued");
        audio.setMuted(false);
        audio.play(SOUND_APPLE);
        require(audio.impl->submitted == submitted + 1, "Unmuting did not restore playback");
        audio.impl->master->GetVolume(&volume);
        require(volume == 0, "Unmuting a silent test enabled speakers");
        std::puts("Audio smoke passed (17 effects, six rising apple cues, stereo panning, voice reuse, twenty-four level themes, crossfaded loops, independent volumes, mute/resume, silent output).");
    } else std::puts("Audio synthesis passed; output device unavailable, playback test skipped.");
}

} // namespace snake
