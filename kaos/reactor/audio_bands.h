#pragma once

#include "kaos/reactor/effect_params.h"

namespace kaos::reactor {

struct AudioAnalysis;

// How a role turns hits into a value.
inline constexpr float kHitFrame   = 0.f;    // 1 on the frame of the hit only
inline constexpr float kHitDecayFx = -1.f;   // an envelope with the effect's own Decay slider

enum AudioRoleKind : int {
    kRoleValue = 0,   // a value each frame: the level, or a hit envelope
    kRoleTrigger,     // events only: hits or accents, may be off; no amount
};

// One audio input of an effect, with its default source.
struct AudioRoleSpec {
    int         row, slot;
    const char* key;      // saved as "<group>.<key>"
    const char* group;
    const char* label;
    int         source, signal;
    float       decay;    // hit envelope time constant, s, or kHitFrame / kHitDecayFx
    int         kind;
    const char* tip;
};

// Every audio input of every effect. Defaults reproduce the wiring before the bands:
// bass -> Lows level, beat -> Full hit, onset -> Change hit, treble -> Highs level,
// mid -> Mids level, loudness -> Full level.
extern const AudioRoleSpec kAudioRoles[];
extern const int           kAudioRoleCount;
const AudioRoleSpec*       FindAudioRole(int row, int slot);

// Defaults of all picks, as kAudioRoles gives them.
void DefaultAudioPicks(AudioPick (&picks)[kAudioRows][kAudioSlots]);

// One pick at a time t: amount x level, or amount x the hit envelope with `decay`
// (kHitFrame: 1 on the hit's frame only).
AudioValue EvaluatePick(const AudioAnalysis& a, const AudioPick& pick, float t, float decay);

// Every pick of `p` at time t into p.audio. Without audio, everything is zero.
void EvaluateAudio(const AudioAnalysis& a, float t, EffectParams& p);

} // namespace kaos::reactor
