#pragma once

namespace kaos::reactor {

// What an effect can react to: five frequency bands, the whole spectrum, and two
// measures of the spectrum's shape. Every source has a level and two kinds of events
// (see AudioSignal).
enum AudioSource : int {
    kSourceLows = 0,
    kSourceLowMids,
    kSourceMids,
    kSourceHighMids,
    kSourceHighs,
    kSourceFull,         // the whole spectrum
    kSourceBrightness,   // spectral centroid
    kSourceChange,       // spectral flux
    kAudioSourceCount
};
inline constexpr int kSpectrumBands = 5;   // Lows to Highs, edge to edge
inline constexpr int kSourceOff     = -1;  // a trigger that never fires

enum AudioSignal : int {
    kSignalLevel = 0,   // the normalized level, 0 to 1
    kSignalHit,         // a transient: a quick rise of the level
    kSignalAccent,      // a hit far above the hits around it, e.g. after a quiet passage
    kAudioSignalCount
};

const char* AudioSourceName(int source);     // "Lows", "Low-mids", ...
const char* AudioSourceKey(int source);      // "lows", "low_mids", ... (saved in projects)
const char* AudioSourceMeter(int source);    // four characters, for the HUD
const char* AudioSignalName(int signal);     // "Level", "Hit", "Accent"
const char* AudioSignalKey(int signal);
int         AudioSourceFromKey(const char* key);   // kSourceOff when unknown
int         AudioSignalFromKey(const char* key);   // kSignalLevel when unknown

// The analysis settings of a project: the band edges, and how the hits are picked.
struct AudioBandSettings {
    // Lows from edges[0] to edges[1], ..., Highs from edges[4] to edges[5], in Hz.
    float edges[kSpectrumBands + 1]{20.f, 150.f, 500.f, 2000.f, 6000.f, 20000.f};
    // Shortest time between two hits of a source, seconds.
    float hit_gap[kAudioSourceCount]{0.066f, 0.066f, 0.066f, 0.066f, 0.066f, 0.25f, 0.066f, 0.05f};
    // A rise is a hit when it reaches this share of the strongest rise around it. Change
    // (spectral flux) rises in many small steps, so it takes a lower share.
    float hit_sensitivity[kAudioSourceCount]{0.45f, 0.45f, 0.45f, 0.45f, 0.45f, 0.45f, 0.45f, 0.1f};

    bool operator==(const AudioBandSettings&) const = default;
};

// One audio input of an effect: a source, its level or its hits, and how much of it.
struct AudioPick {
    float source{kSourceFull};   // AudioSource, or kSourceOff
    float signal{kSignalLevel};  // AudioSignal
    float amount{1.f};
};

inline constexpr int kAudioSlots = 8;   // inputs per effect row (4 for the shader rows)

// The analysis evaluated for each role at a time.
struct AudioValue {
    float value{0.f};      // amount x (level, or the hit envelope)
    float event{-1.f};     // analysis frame of the last hit (hit and accent picks), or -1
    float count{0.f};      // hits up to now
    float strength{0.f};   // strength of the last hit, 0 to 1
    float period{0.5f};    // seconds between the last two hits
};

} // namespace kaos::reactor
