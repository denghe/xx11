#include "pch.h"
#include "music.h"
#include <map>

namespace snake::soundtrack {
namespace {
enum Style : unsigned { Forest, Cafe, Moon, Coast, Garden, Neon, Sprint, Space, StyleCount };
enum Voice { Wood, Rhodes, Glass, Guitar, Piano, Synth, Strings, Bell, Pad, Bass, Pluck,
             Kick, Rim, Shaker, Snare, VoiceCount };

struct Song {
    Style style;
    int tonic;
    unsigned bpm;
    std::string_view chords;
    std::string_view melody;
};

// Scale degrees 1..9, a and b span an octave and a fourth. Each group of
// eight eighth notes is one bar. Dots leave space for the accompaniment.
constexpr Song songs[] = {
    // Orchard
    {Forest, 52, 115, "11664455", "1356.532" "3587.653" "6135.321" "36.86535"
                                "4685.645" "8645.465" "5798.753" "2575.421"},
    // Corner Table
    {Cafe, 55, 104, "25113625", "4..65.24" "3.2..75." "1..35.6." "8.7.5..3"
                              "7..95.37" "6.3..21." "2.46.5.4" "2..75..."},
    // Pearl Lake
    {Moon, 53, 86, "64153645", "6...8.7." "6..4..3." "5...3.2." "2..7...."
                             "3.5...7." "8..6..5." "4...6.8." "7..5..3."},
    // Sandbar
    {Coast, 57, 112, "14516425", "5.3.135." "6.46.8.6" "7.5..257" "8..535.."
                               "6.3.6.53" "4.6..864" "2..426.4" "5.27.5.."},
    // Petal Path
    {Garden, 58, 108, "15364125", "3..58.75" "2..57.65" "3..57.95" "6..38.6."
                                "4.6.8..a" "8.5.3..1" "2.4.6..4" "5...2..."},
    // Night Tram
    {Neon, 51, 124, "66441535", "6.6.3..6" "8.7..63." "4.4.1..4" "6.5..41."
                              "1.358..7" "5.257..5" "3.537..9" "7..5.2.."},
    // Ridgeline
    {Sprint, 56, 148, "62346455", "6368.768" "4264.246" "5375.357" "6486.468"
                                "8683.686" "a864.648" "9752.579" "7572.5.."},
    // Blue Orbit
    {Space, 54, 80, "61453642", "3....6.." "8...5..." "6....4.1" "2......."
                              "7....9.." "8...6..." "4..68..." "9....6.."},
    // Rain Canopy
    {Forest, 57, 121, "46251451", "4.6864.1" "3.6863.1" "2.4642.6" "5.2725.."
                               "8.5358.7" "6.4846.8" "7.5257.2" "3.1.5..."},
    // Last Train
    {Cafe, 53, 96, "36251425", "7.5..3.5" "6..83..6" "4.2..4.6" "7..52..."
                             "3.5..8.5" "6..4.1.4" "2.4..64." "5..2..7."},
    // Fireflies
    {Moon, 57, 94, "14653541", "8..5..3." "4...6..8" "6..3..1." "2...5..."
                             "3..7..9." "7...5..2" "4..6..8." "5...3..."},
    // Sailing Home
    {Coast, 52, 118, "41652511", "6..48.64" "5.35.1.3" "6..38.63" "5.27.5.."
                               "4..26.42" "7.52.5.7" "8..53.21" "1.35.3.."},
    // Morning Dew
    {Garden, 55, 98, "16413541", "5.3..12." "3.6..83." "6.4..18." "5.3..2.."
                               "7.5..39." "5.7..92." "8.6..45." "3..21..."},
    // Crosswalk
    {Neon, 56, 130, "45663456", "4..46.8." "5..57.9." "6..68.a." "8.3.6..5"
                              "3..35.7." "4..46.8." "5.7.9..7" "6.3.8..3"},
    // Slipstream
    {Sprint, 53, 156, "15154625", "135.853." "257.975." "358.a85." "579.b97."
                                "468.a64." "368.863." "246.964." "752.5.7."},
    // Pale Rings
    {Space, 59, 84, "42651364", "4...1..4" "6.....2." "3...6..8" "7.....5."
                              "8...5..3" "7.....9." "6...3..1" "4.....6."},
    // Twig Dance
    {Forest, 55, 127, "16251451", "1.3.5.32" "6.8.3.68" "2.4.6.42" "7.5.2.57"
                               "8.5.3.58" "4.8.6.46" "5.9.7.25" "3.2.1..."},
    // Velvet Booth
    {Cafe, 58, 110, "62513625", "3..6.8.7" "6..4.2.." "5..7.9.7" "8..5.3.."
                              "5..7.3.5" "6..3.1.3" "4..6.4.2" "2..75..2"},
    // Silver Reeds
    {Moon, 52, 90, "43612561", "6.8...4." "5.7...3." "6.3...1." "3...5..."
                             "4.6...9." "7.5...2." "8.6...3." "1...3..."},
    // Lagoon
    {Coast, 55, 106, "12516451", "3.58..53" "4.69..64" "5.79..75" "3.58..5."
                               "8.63..68" "6.48..64" "7.52..57" "8.53..1."},
    // Wild Roses
    {Garden, 53, 114, "41562351", "8..64.68" "5..31.35" "7..52.57" "8..63.6."
                                "6..42.46" "7..53.57" "9..75.42" "3..51..."},
    // Afterglow
    {Neon, 54, 136, "13645156", "1.5..385" "3.7..597" "6.8..368" "4.6..148"
                              "5.7..257" "8.5..315" "7.9..752" "6.3..6.."},
    // Summit
    {Sprint, 59, 162, "64652351", "68.36876" "48.64864" "68.38a86" "57.25797"
                                "46.24642" "57.35753" "79.57542" "35.18..."},
    // Event Horizon
    {Space, 51, 88, "36514256", "7..3...." "6...8..3" "2..5...." "3...5..8"
                              "a..8...." "9...6..4" "5..7...." "8...6..."}
};

static_assert(std::size(songs) == trackCount && trackCount == 3 * StyleCount);
static_assert([] {
    for (unsigned i = 0; i < trackCount; ++i) {
        const auto& s = songs[i];
        if (s.style != i % StyleCount || s.chords.size() != 8 || s.melody.size() != 64 ||
            s.chords.find_first_not_of("1234567") != s.chords.npos ||
            s.melody.find_first_not_of(".123456789ab") != s.melody.npos) return false;
        for (unsigned j = 0; j < i; ++j)
            if (songs[j].melody == s.melody) return false;
    }
    return true;
}());

struct Arrangement {
    Voice lead;
    unsigned kicks, snares, hats, bass;
    float swing, delayBeats, echo;
};

constexpr Arrangement styles[] = {
    {Wood,    0x11, 0x40, 0xaa, 0x49, .00f, .25f, .09f},
    {Rhodes,  0x29, 0x44, 0xaa, 0x21, .17f, .33f, .08f},
    {Glass,   0x00, 0x00, 0x00, 0x01, .00f, .75f, .21f},
    {Guitar,  0x21, 0x44, 0xff, 0x29, .06f, .50f, .12f},
    {Piano,   0x00, 0x00, 0x00, 0x11, .00f, .37f, .11f},
    {Synth,   0x55, 0x44, 0xaa, 0xaa, .00f, .75f, .16f},
    {Strings, 0x51, 0x44, 0xff, 0x55, .00f, .25f, .08f},
    {Bell,    0x00, 0x00, 0x00, 0x01, .00f, .75f, .29f}
};
static_assert(std::size(styles) == StyleCount);

// Render a reusable note once per pitch and instrument in each song.
std::vector<float> makeNote(Voice voice, int midi) {
    const float hz = 440.f * std::exp2((midi - 69) / 12.f);
    constexpr float tau = 2 * std::numbers::pi_v<float>;
    const float step = tau * hz / sampleRate;
    const float lengths[] = {.85f, 1.25f, 1.8f, 1.f, 1.4f, .45f, .23f, 2.4f,
                             3.5f, .95f, .38f, .32f, .12f, .09f, .23f};
    const float rates[] = {6, 3.8f, 2.7f, 2, 3, 6, 8, 1.8f, .34f, 3, 12, 18, 42, 58, 21};
    static_assert(std::size(lengths) == VoiceCount && std::size(rates) == VoiceCount);
    std::vector<float> samples(static_cast<unsigned>(lengths[voice] * sampleRate));
    const float attack = voice == Pad ? .23f : voice == Strings ? .026f : voice == Rhodes ? .012f : .003f;
    const float release = voice == Pad ? .55f : .045f;
    const float decay = std::exp(-rates[voice] / sampleRate);
    float level = 1, previous = 0;
    unsigned random = 0x6d757369u + midi;
    auto noise = [&] {
        random = random * 1664525u + 1013904223u;
        return float(random >> 8) / 8388607.5f - 1;
    };
    // A fractional delay and low-pass feedback model a decaying plucked string.
    const float period = sampleRate / hz;
    const unsigned delay = unsigned(period);
    const float fraction = period - delay;
    float excitation = 0;
    for (unsigned i = 0; i < samples.size(); ++i) {
        const float t = float(i) / sampleRate, p = i * step;
        float v = 0;
        switch (voice) {
        case Wood:
            v = std::sin(p) + .46f * std::sin(3.98f*p) * level*level + .2f * std::sin(9.24f*p) * std::pow(level, 7.f);
            break;
        case Rhodes:
            v = std::sin(p + 1.7f * level*level * std::sin(2*p)) + .22f * std::sin(1.003f*p);
            break;
        case Glass:
            v = std::sin(p) + .52f * std::sin(2.71f*p) * level + .2f * std::sin(5.42f*p) * level*level;
            break;
        case Guitar:
            if (i <= delay) {
                excitation = .7f * excitation + .3f * noise();
                v = .64f * std::sin(p) + .32f * std::sin(2*p) + .42f * excitation;
            } else {
                v = .993f * std::lerp(samples[i-delay], samples[i-delay-1], fraction);
            }
            break;
        case Piano:
            v = std::sin(p) + .32f * std::sin(1.002f*p) + level * (.4f * std::sin(2.001f*p) + .2f * std::sin(3.01f*p));
            break;
        case Synth:
            v = std::sin(p + level * std::sin(p)) + .48f * std::sin(.994f*p) + .32f * std::sin(2.01f*p);
            break;
        case Strings:
            v = std::sin(p) + .65f * std::sin(1.006f*p) + .45f * std::sin(2*p) + .34f * std::sin(3*p) + .2f * std::sin(5*p);
            break;
        case Bell:
            v = std::sin(p + level * std::sin(1.414f*p)) + .28f * std::sin(4.07f*p) * level;
            break;
        case Pad:
            v = .48f * (std::sin(p) + std::sin(1.005f*p) + .38f * std::sin(.499f*p));
            break;
        case Bass:
            v = std::sin(p) + .32f * std::sin(2*p) + .14f * std::sin(3*p);
            break;
        case Pluck:
            v = std::sin(p) + level * (.36f * std::sin(2*p) + .29f * std::sin(3*p));
            break;
        case Kick:
            v = std::sin(tau * (52*t + 2.8f * (1 - std::exp(-40*t))));
            break;
        case Rim:
            v = .65f * std::sin(2*p) + .35f * noise();
            break;
        case Shaker: {
            const float next = noise();
            v = next - previous;
            previous = next;
            break;
        }
        case Snare:
            v = .55f * noise() + .45f * std::sin(p);
            break;
        }
        samples[i] = v;
        level *= decay;
        if (voice != Guitar) samples[i] *= level;
    }
    for (size_t i = 0; i < samples.size(); ++i) {
        const float fade = std::min(float(i) / (attack * sampleRate),
                                    float(samples.size() - 1 - i) / (release * sampleRate));
        samples[i] *= std::min(1.f, fade);
    }
    return samples;
}

struct Stereo { float left, right; };

int pitch(int tonic, int degree) {
    constexpr int scale[] = {0, 2, 4, 5, 7, 9, 11};
    return tonic + 12 * (degree / 7) + scale[degree % 7];
}
} // namespace

unsigned barFrames(unsigned track) {
    return 4 * (sampleRate * 60 / songs[track].bpm);
}

std::vector<std::int16_t> render(unsigned track) {
    const auto& song = songs[track];
    const auto& style = styles[song.style];
    const unsigned beat = barFrames(track) / 4;
    const unsigned frames = bars * barFrames(track);
    std::vector<Stereo> mix(frames);
    std::map<std::pair<Voice, int>, std::vector<float>> cache;
    auto play = [&](unsigned start, Voice voice, int midi, float gain, float pan = 0.f) {
        auto& note = cache[{voice, midi}];
        if (note.empty()) note = makeNote(voice, midi);
        const float left = gain * std::sqrt(1-pan), right = gain * std::sqrt(1+pan);
        unsigned pos = start;
        for (float v : note) {
            if (pos == frames) pos = 0;
            mix[pos].left += left * v;
            mix[pos].right += right * v;
            ++pos;
        }
    };

    for (unsigned bar = 0; bar < bars; ++bar) {
        const unsigned row = bar % 8;
        const int root = song.chords[row] - '1';
        auto chord = [&](int offset) { return pitch(song.tonic, root + offset); };
        const bool reprise = bar >= 8;
        for (unsigned j = 0; j < 8; ++j) {
            const unsigned at = bar * 4 * beat + (j * beat + (j % 2 ? unsigned(style.swing * beat) : 0)) / 2;
            const unsigned bit = 1u << j;
            const char key = song.melody[8*row+j];
            if (key != '.') {
                const int degree = key >= 'a' ? key - 'a' + 9 : key - '1';
                const int lead = pitch(song.tonic + 12, degree);
                play(at, style.lead, lead, j % 4 ? .17f : .21f, (bar % 2 ? .11f : -.11f));
                if (reprise && j % 4 == 0)
                    play(at, style.lead, pitch(song.tonic + 12, degree + 2), .064f, .34f);
            }
            if (style.bass & bit) {
                const int bass = chord(j >= 4 && song.style != Neon ? 4 : 0) - 12;
                play(at, Bass, bass, song.style == Space ? .10f : .18f);
            }
            if (style.kicks & bit) play(at, Kick, 36, song.style == Neon ? .26f : .18f);
            if (style.snares & bit) play(at, song.style == Forest || song.style == Coast ? Rim : Snare, 53, .09f);
            if (style.hats & bit) play(at, Shaker, 60, j % 2 ? .034f : .018f, -.38f);

            // The second phrase adds harmony, fills and answering voices.
            switch (song.style) {
            case Forest:
                if (j == 2 || j == 6 || (reprise && j == 5))
                    play(at, Pluck, chord(j == 2 ? 4 : 2), .14f, .5f);
                break;
            case Cafe:
            case Coast:
                if (j == 1 || j == 6 || (reprise && j == 3)) {
                    const bool strum = song.style == Coast;
                    for (int k = 0; k < (strum ? 3 : 4); ++k)
                        play(at + (strum ? k * 540 : 0), style.lead, chord(2*k), .058f, -.55f + .33f*k);
                }
                break;
            case Moon:
                if (!j) for (int k = 0; k < 3; ++k)
                    play(at, Pad, chord(k*2), .085f, .54f * (k-1));
                if (reprise && j == 5) play(at, Piano, chord(4), .068f, -.55f);
                break;
            case Space:
                if (!j) {
                    play(at, Pad, chord(0) - 12, .125f, -.25f);
                    play(at, Pad, chord(4), .098f, .43f);
                }
                if (j == 3) play(at, Pad, chord(9), .071f, -.6f);
                if (reprise && j == 6) play(at, Glass, chord(11), .045f, .62f);
                break;
            case Garden:
                if (j % 2 || (reprise && j == 4))
                    play(at, Pluck, chord(j == 3 ? 4 : j == 5 ? 7 : 2), .115f, j < 4 ? -.52f : .52f);
                break;
            case Neon:
                if (j % 2 || reprise)
                    play(at + beat/4, Synth, chord(j % 3 * 2), .047f, j % 2 ? -.47f : .47f);
                break;
            case Sprint:
                play(at, Strings, chord(j % 2 ? 4 : 0), .067f, j % 2 ? .55f : -.55f);
                if (reprise && row % 2 && j == 7) play(at + beat/4, Snare, 55, .085f);
                break;
            }
        }
    }

    cache.clear();
    // Circular stereo echoes preserve the tails across the loop seam.
    const unsigned lag = unsigned(style.delayBeats * beat);
    std::vector<float> echo(frames);
    for (unsigned i = 0; i < frames; ++i) echo[i] = (mix[i].left + mix[i].right) * .5f;
    float peak = 0;
    double energy = 0;
    for (unsigned i = 0; i < frames; ++i) {
        auto& [l, r] = mix[i];
        l += style.echo * echo[(i + frames - lag) % frames];
        r += style.echo * echo[(i + frames - lag - 1073) % frames];
        const float fade = std::min(1.f, std::min(i, frames-1-i) / 240.f);
        l *= fade;
        r *= fade;
        peak = std::max({peak, std::abs(l), std::abs(r)});
        energy += l*l + r*r;
    }
    const float scale = std::min(14600.f / peak, 2300.f / float(std::sqrt(energy / (frames * channels))));
    std::vector<std::int16_t> pcm(frames * channels);
    for (unsigned i = 0; i < frames; ++i) {
        pcm[2*i] = std::int16_t(mix[i].left * scale);
        pcm[2*i+1] = std::int16_t(mix[i].right * scale);
    }
    return pcm;
}
} // namespace snake::soundtrack
