#include "pch.h"
#include "audio.h"

namespace snake {
namespace {
constexpr uint sampleRate = 48000;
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

struct Score {
    uint bpm;
    int roots[8];
    uint minorBars;
    int melody[8][8]; // MIDI pitches in eighth notes. Zero leaves a rest.
    int arp[8];
    uint kicks; // One bit per eighth note.
    int ending[2]{}; // Optional final two lead notes on the second pass.
};

constexpr Score scores[] = {
    // Orchard
    {120, {48, 48, 45, 45, 41, 41, 43, 43}, 0x0c, {
        {72, 76, 79, 81, 79, 76, 74, 76}, {76, 79, 84, 83, 81, 79, 76, 74},
        {69, 72, 76, 79, 76, 72, 71, 72}, {76, 81, 79, 76, 72, 76, 79, 76},
        {77, 81, 84, 81, 79, 77, 76, 77}, {81, 79, 77, 76, 74, 72, 74, 76},
        {79, 83, 86, 83, 81, 79, 76, 74}, {71, 74, 79, 81, 79, 76, 74, 71}
    }, {0, 7, 12, 7, 4, 7, 12, 7}, 0x11, {74, 72}},
    // Side Street
    {125, {43, 47, 48, 50, 43, 40, 45, 50}, 0x62, {
        {79, 0, 74, 76, 0, 79, 83, 81}, {78, 0, 74, 0, 71, 74, 78, 0},
        {76, 0, 79, 84, 0, 83, 79, 76}, {74, 78, 81, 0, 78, 0, 76, 78},
        {79, 0, 83, 86, 0, 83, 81, 79}, {76, 0, 71, 74, 0, 76, 79, 0},
        {81, 79, 76, 0, 72, 76, 81, 0}, {78, 0, 81, 0, 86, 81, 78, 74}
    }, {7, 12, 4, 12, 7, 12, 4, 7}, 0x29},
    // Moonlit Pond
    {128, {45, 41, 48, 43, 45, 40, 41, 40}, 0x31, {
        {76, 0, 0, 72, 71, 0, 69, 0}, {72, 0, 77, 0, 76, 0, 72, 0},
        {79, 0, 0, 76, 74, 0, 72, 76}, {71, 0, 74, 0, 79, 0, 0, 0},
        {81, 0, 0, 79, 76, 0, 72, 0}, {71, 0, 76, 0, 79, 0, 76, 0},
        {77, 0, 0, 76, 72, 0, 69, 72}, {71, 0, 0, 68, 71, 0, 76, 0}
    }, {12, 7, 4, 0, 4, 7, 12, 7}, 0x21},
    // Switchbacks
    {144, {50, 45, 46, 41, 43, 50, 46, 45}, 0x33, {
        {74, 77, 81, 0, 74, 81, 84, 0}, {81, 76, 72, 76, 69, 0, 72, 0},
        {70, 74, 77, 0, 74, 77, 82, 0}, {81, 77, 72, 77, 69, 0, 72, 0},
        {79, 82, 86, 0, 82, 79, 74, 0}, {77, 81, 86, 0, 84, 81, 77, 74},
        {82, 0, 77, 74, 70, 74, 77, 0}, {76, 73, 69, 0, 81, 79, 76, 73}
    }, {0, 12, 7, 4, 12, 7, 4, 7}, 0x49},
    // Solar Sprint
    {150, {41, 43, 40, 45, 41, 43, 48, 48}, 0x0c, {
        {77, 0, 81, 84, 89, 84, 81, 77}, {79, 0, 83, 86, 88, 86, 83, 79},
        {76, 79, 83, 0, 86, 83, 79, 76}, {81, 84, 88, 0, 86, 84, 81, 79},
        {77, 81, 84, 81, 77, 0, 76, 77}, {79, 83, 86, 83, 79, 0, 81, 83},
        {84, 0, 79, 76, 84, 0, 79, 76}, {72, 76, 79, 84, 88, 84, 79, 76}
    }, {0, 4, 7, 12, 7, 4, 7, 12}, 0x55}
};

constexpr uint trackCount = 24;
constexpr uint baseTrackCount = std::size(scores);
constexpr uint bars = 16;

Samples makeMusic(const Score& score, int transpose = 0, uint tempoScale = 100) {
    const uint beatSamples = sampleRate * 60 * 100 / (score.bpm * tempoScale), barSamples = beatSamples * 4;
    std::vector<float> mix(bars * barSamples);
    auto note = [&](uint start, uint duration, int midi, float gain, bool bass) {
        const double hz = 440 * std::pow(2.0, (midi - 69) / 12.0);
        const uint count = std::min(duration, static_cast<uint>(mix.size()) - start);
        for (uint i = 0; i < count; ++i) {
            const double phase = 2 * std::numbers::pi * hz * i / sampleRate;
            const float attack = std::min(float(i) / (sampleRate * .006f), 1.0f);
            const float release = std::min(float(count - 1 - i) / (sampleRate * .025f), 1.0f);
            const float decay = std::exp(-float(i) / count * (bass ? 2.5f : 1.8f));
            const double wave = bass ? std::sin(phase) + .12 * std::sin(2 * phase) :
                std::sin(phase) + .22 * std::sin(3 * phase) + .08 * std::sin(5 * phase);
            mix[start + i] += static_cast<float>(wave * gain * attack * release * decay);
        }
    };
    uint random = 0x6d757369;
    auto drum = [&](uint start, uint duration, uint kind) {
        const uint count = std::min(duration, static_cast<uint>(mix.size()) - start);
        double phase = 0;
        float previousNoise = 0;
        for (uint i = 0; i < count; ++i) {
            random = random * 1664525u + 1013904223u;
            const float noise = float(random >> 8) / 8388607.5f - 1;
            const float t = float(i) / sampleRate;
            phase += 2 * std::numbers::pi * (kind == 0 ? 55 + 100 * std::exp(-t * 35) : 180) / sampleRate;
            const float envelope = std::min(t / .002f, 1.0f) * std::exp(-t * (kind == 2 ? 85 : 25)) *
                std::min(float(count - 1 - i) / (sampleRate * .008f), 1.0f);
            const double wave = kind == 0 ? std::sin(phase) * .10 : kind == 1 ?
                (noise * .8 + std::sin(phase) * .2) * .065 : (noise - previousNoise) * .018;
            mix[start + i] += static_cast<float>(wave * envelope);
            previousNoise = noise;
        }
    };
    for (uint bar = 0; bar < bars; ++bar) {
        const uint start = bar * barSamples;
        const uint row = bar % 8;
        const int root = score.roots[row] + transpose;
        for (uint eighth = 0; eighth < 8; ++eighth) {
            const uint at = start + eighth * beatSamples / 2;
            int lead = score.melody[row][eighth] ? score.melody[row][eighth] + transpose : 0;
            if (lead) {
                if (bar >= 8 && eighth == 3) lead += lead <= 81 ? 12 : -12;
                if (bar == bars - 1 && eighth >= 6 && score.ending[0]) lead = score.ending[eighth - 6];
                const bool hold = eighth < 7 && !score.melody[row][eighth + 1];
                note(at, beatSamples * (hold ? 86 : 43) / 100, lead, .115f, false);
            }
            int interval = score.arp[eighth];
            if ((score.minorBars & (1u << row)) && interval == 4) interval = 3;
            note(at, beatSamples / 3, root + 12 + interval, .028f, false);
            drum(at, sampleRate * 6 / 100, 2);
            if (score.kicks & (1u << eighth)) drum(at, sampleRate * 14 / 100, 0);
        }
        for (uint beat = 0; beat < 4; ++beat) {
            note(start + beat * beatSamples, beatSamples * 82 / 100,
                 root - 12 + (beat & 1 ? 7 : 0), .085f, true);
            if (beat & 1) drum(start + beat * beatSamples, sampleRate * 14 / 100, 1);
        }
    }
    Samples result(mix.size());
    for (size_t i = 0; i < mix.size(); ++i)
        result[i] = static_cast<std::int16_t>(std::clamp(mix[i], -.85f, .85f) * 32767);
    return result;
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
    std::array<Samples, SOUND_COUNT> bank = makeBank();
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
        for (uint i = 0; i < trackCount; ++i) {
            const uint base = i % baseTrackCount;
            music[i] = makeMusic(scores[base], int(i / baseTrackCount) * 2 - 8, 96 + (i / baseTrackCount) * 3);
        }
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

Audio::Audio(bool silent) : impl(std::make_unique<Impl>()) { impl->initialize(silent); }
Audio::~Audio() = default;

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
    uint selected = level <= 5 ? level - 1 : 5 + std::min((level - 6) / 5, 19u);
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
    Audio audio(true);
    for (uint track = 0; track < trackCount; ++track) {
        const auto& music = audio.impl->music[track];
        const uint group = track / baseTrackCount;
        const uint barSamples = sampleRate * 60 * 100 / (scores[track % baseTrackCount].bpm * (96 + group * 3)) * 4;
        require(music.size() == bars * barSamples && !music.front() && !music.back(),
                "Music length or loop boundary is invalid");
        double musicEnergy = 0;
        for (uint bar = 0; bar < bars; ++bar) {
            double energy = 0;
            for (uint i = bar * barSamples; i < (bar + 1) * barSamples; ++i) {
                const int sample = music[i];
                require(std::abs(sample) < 16000, "Music clips or exceeds the volume budget");
                if (i) require(std::abs(sample - music[i - 1]) < 6000, "Music contains a discontinuity");
                energy += double(sample) * sample;
            }
            require(std::sqrt(energy / (barSamples)) > 300, "Music contains an empty bar");
            musicEnergy += energy;
        }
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
        audio.impl->music[0].resize(sampleRate / 10);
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
        } while (musicState.SamplesPlayed <= 3 * audio.impl->music[0].size() &&
                 std::chrono::steady_clock::now() < musicDeadline);
        require(musicState.BuffersQueued == 1 && musicState.SamplesPlayed > 3 * audio.impl->music[0].size(),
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
        for (uint level : {2u, 3u, 4u, 5u, 6u, 5u, 50u, 1u}) {
            audio.setMuted(level == 3);
            audio.setMusicLevel(level);
            audio.setMusicLevel(level);
            for (uint fade = 0; fade < 450; fade += 25) audio.updateMusicFade(25);
            require(audio.impl->musicVoice != nullptr, "Music switch disabled audio");
            Sleep(20);
            audio.impl->musicVoice->GetState(&musicState);
            const uint expected = level <= 5 ? level - 1 : 5 + std::min((level - 6) / 5, 19u);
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
