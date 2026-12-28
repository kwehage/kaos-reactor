#include "kaos/reactor/audio_bands.h"

#include "kaos/reactor/audio_analysis.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace kaos::reactor {

static const char* const kSourceNames[kAudioSourceCount] = {
    "Lows", "Low-mids", "Mids", "High-mids", "Highs", "Full", "Brightness", "Change"};
static const char* const kSourceKeys[kAudioSourceCount] = {
    "lows", "low_mids", "mids", "high_mids", "highs", "full", "brightness", "change"};
static const char* const kSourceMeters[kAudioSourceCount] = {
    "LOW ", "LMID", "MID ", "HMID", "HIGH", "FULL", "BRIT", "CHNG"};
static const char* const kSignalNames[kAudioSignalCount] = {"Level", "Hit", "Accent"};
static const char* const kSignalKeys[kAudioSignalCount]  = {"level", "hit", "accent"};

const char* AudioSourceName(int s)  { return s >= 0 && s < kAudioSourceCount ? kSourceNames[s] : "Off"; }
const char* AudioSourceKey(int s)   { return s >= 0 && s < kAudioSourceCount ? kSourceKeys[s] : "off"; }
const char* AudioSourceMeter(int s) { return s >= 0 && s < kAudioSourceCount ? kSourceMeters[s] : "    "; }
const char* AudioSignalName(int s)  { return s >= 0 && s < kAudioSignalCount ? kSignalNames[s] : "Level"; }
const char* AudioSignalKey(int s)   { return s >= 0 && s < kAudioSignalCount ? kSignalKeys[s] : "level"; }

int AudioSourceFromKey(const char* key) {
    for (int s = 0; s < kAudioSourceCount; ++s)
        if (std::strcmp(key, kSourceKeys[s]) == 0) return s;
    return kSourceOff;
}

int AudioSignalFromKey(const char* key) {
    for (int s = 0; s < kAudioSignalCount; ++s)
        if (std::strcmp(key, kSignalKeys[s]) == 0) return s;
    return kSignalLevel;
}

// Short names for the table below.
static constexpr int   L = kSourceLows, LM = kSourceLowMids, M = kSourceMids, HM = kSourceHighMids,
                       H = kSourceHighs, F = kSourceFull, B = kSourceBrightness, C = kSourceChange;
static constexpr int   LV = kSignalLevel, HT = kSignalHit, AC = kSignalAccent;
static constexpr float kEnv = 0.12f;   // the usual hit envelope, seconds
static constexpr int   V = kRoleValue, T = kRoleTrigger;

const AudioRoleSpec kAudioRoles[] = {
    // ── Warps ──
    {FX_WAVE, 0, "swell", "wave_warp", "Swell", L, LV, kEnv, V, "Height of the waves."},
    {FX_WAVE, 1, "sway", "wave_warp", "Sway", M, LV, kEnv, V, "How far the cross waves sway."},
    {FX_DISPLACEMENT, 0, "drive", "displacement_warp", "Drive", L, LV, kEnv, V, "Strength of the displacement."},
    {FX_PERLIN, 0, "drive", "perlin_warp", "Drive", M, LV, kEnv, V, "Strength of the noise warp."},
    {FX_BARREL, 0, "drive", "barrel_lens", "Drive", L, LV, kEnv, V, "Strength of the lens bulge."},
    {FX_RIPPLE, 0, "drive", "ripple", "Drive", L, LV, kEnv, V, "Height of the ripples."},
    {FX_POLAR, 0, "drive", "polar_warp", "Drive", M, LV, kEnv, V, "Strength of the polar warp."},
    {FX_PIXELATE, 0, "drive", "pixelate", "Drive", L, LV, kEnv, V, "Size of the pixels."},
    {FX_ZOOM, 0, "drive", "zoom_pulse", "Drive", F, LV, kEnv, V, "Steady zoom with the music."},
    {FX_ZOOM, 1, "pulse", "zoom_pulse", "Pulse", F, HT, kHitFrame, V, "A zoom jump on each hit."},
    {FX_TWIST, 0, "drive", "twist", "Drive", F, LV, kEnv, V, "Steady twist with the music."},
    {FX_TWIST, 1, "pulse", "twist", "Pulse", F, HT, kHitFrame, V, "Extra twist on each hit."},
    {FX_SHATTER, 0, "drive", "shatter", "Drive", F, LV, kEnv, V, "Steady spread of the shards."},
    {FX_SHATTER, 1, "pulse", "shatter", "Pulse", F, HT, kHitFrame, V, "The shards fly apart on each hit."},
    {FX_SHATTER, 2, "flicker", "shatter", "Flicker", C, HT, kHitFrame, V, "A smaller jolt on each hit."},
    {FX_MIRROR, 0, "pulse", "mirror", "Pulse", F, HT, kHitFrame, V, "The mirror snaps in on each hit."},
    {FX_MIRROR, 1, "flicker", "mirror", "Flicker", C, HT, kHitFrame, V, "A smaller snap on each hit."},
    {FX_MIRROR, 2, "angle", "mirror", "Angle", B, LV, kEnv, V, "Turns the mirror axis."},
    {FX_TUNNEL, 0, "drive", "tunnel", "Drive", F, LV, kEnv, V, "Depth of the tunnel."},
    {FX_TUNNEL, 1, "pulse", "tunnel", "Pulse", F, HT, kHitFrame, V, "A jump forward on each hit."},
    {FX_TUNNEL, 2, "spin", "tunnel", "Spin", B, LV, kEnv, V, "Turns the tunnel."},
    {FX_JULIA, 0, "drive", "julia", "Drive", F, LV, kEnv, V, "How far the fractal's constant orbits."},
    {FX_BURNING_SHIP, 0, "drive", "burning_ship", "Drive", F, LV, kEnv, V, "Zooms the fractal in."},
    {FX_SLICES, 0, "pulse", "strip_offset", "Pulse", F, HT, kEnv, V, "Throws the strips on each hit."},
    {FX_SLICES, 1, "swell", "strip_offset", "Swell", L, LV, kEnv, V, "Throws the strips further."},
    {FX_SLICES, 2, "step", "strip_offset", "Step", F, HT, kEnv, T, "Each of these hits moves other strips."},
    // ── Colour ──
    {FX_HUE_SHIFT, 0, "drive", "hue_shift", "Drive", B, LV, kEnv, V, "Turns the hue."},
    {FX_SATURATION, 0, "drive", "saturation", "Drive", F, LV, kEnv, V, "Boosts the saturation."},
    {FX_BRIGHTNESS, 0, "drive", "brightness", "Drive", F, LV, kEnv, V, "Steady brightening with the music."},
    {FX_BRIGHTNESS, 1, "pulse", "brightness", "Pulse", F, HT, kHitFrame, V, "A flash on each hit."},
    {FX_POSTERIZE, 0, "drive", "posterize", "Drive", C, LV, kEnv, V, "Fewer colour levels."},
    {FX_SOLARIZE, 0, "drive", "solarize", "Drive", F, LV, kEnv, V, "Lowers the solarize threshold."},
    {FX_DUOTONE, 0, "hue", "duotone", "Hue", B, LV, kEnv, V, "Turns the two tones."},
    {FX_CHANNEL_SWAP, 0, "pulse", "channel_swap", "Pulse", F, HT, kHitFrame, V, "Swaps the channels on each hit."},
    {FX_CHANNEL_SWAP, 1, "flicker", "channel_swap", "Flicker", C, HT, kHitFrame, V, "A partial swap on each hit."},
    {FX_CHANNEL_SWAP, 2, "drive", "channel_swap", "Drive", F, LV, kEnv, V, "A steady partial swap."},
    {FX_GLOW, 0, "drive", "glow", "Drive", F, LV, kEnv, V, "Strength of the glow."},
    {FX_EDGE_GLOW, 0, "drive", "edge_glow", "Drive", L, LV, kEnv, V, "Width and strength of the edges."},
    {FX_EDGE_GLOW, 1, "pulse", "edge_glow", "Pulse", F, HT, kHitFrame, V, "The edges flare on each hit."},
    {FX_EDGE_GLOW, 2, "flicker", "edge_glow", "Flicker", C, HT, kHitFrame, V, "A smaller flare on each hit."},
    {FX_EMBOSS, 0, "drive", "emboss", "Drive", H, LV, kEnv, V, "Depth of the emboss."},
    {FX_MORPH, 0, "drive", "erode_dilate", "Loudness", F, LV, kEnv, V, "Loud dilates, quiet erodes."},
    {FX_MORPH, 1, "swell", "erode_dilate", "Swell", L, LV, kEnv, V, "Adds to Loudness."},
    {FX_SCANLINES, 0, "drive", "scanlines", "Drive", L, LV, kEnv, V, "Darkness of the lines."},
    {FX_VIGNETTE, 0, "drive", "vignette", "Drive", F, LV, kEnv, V, "Darkness of the vignette."},
    {FX_CHROMATIC, 0, "drive", "chroma_split", "Drive", H, LV, kEnv, V, "Distance of the split."},
    {FX_CHROMATIC, 1, "pulse", "chroma_split", "Pulse", C, HT, kHitFrame, V, "A wider split on each hit."},
    {FX_FILM_GRAIN, 0, "drive", "film_grain", "Drive", C, LV, kEnv, V, "Strength of the grain."},
    {FX_GLITCH, 0, "pulse", "glitch", "Pulse", F, HT, kHitFrame, V, "A glitch burst on each hit."},
    {FX_GLITCH, 1, "flicker", "glitch", "Flicker", C, HT, kHitFrame, V, "A smaller burst on each hit."},
    {FX_TRAILS, 0, "drive", "trails", "Drive", F, LV, kEnv, V, "Loud passages clear the trails faster."},
    {FX_VORONOI, 0, "drive", "voronoi", "Drive", F, LV, kEnv, V, "Speed of the cells."},
    {FX_VORONOI, 1, "swell", "voronoi", "Swell", L, LV, kEnv, V, "Adds to Drive."},
    {FX_VORONOI, 2, "pulse", "voronoi", "Pulse", F, HT, kHitFrame, V, "The cells jump on each hit."},
    {FX_TV, 0, "energy", "bad_tv", "Energy", F, LV, kEnv, V, "Loudness that breaks the reception (with Reactivity)."},
    {FX_TV, 1, "swell", "bad_tv", "Swell", L, LV, kEnv, V, "Adds to Energy."},
    {FX_TV, 2, "flicker", "bad_tv", "Flicker", C, HT, kHitFrame, V, "Line jitter and snow on each hit."},
    {FX_TV, 3, "pulse", "bad_tv", "Pulse", F, HT, kHitDecayFx, V, "Reception loss on each hit (Hit, Hit Decay)."},
    {FX_HYPNO, 0, "pulse", "hypno", "Pulse", F, HT, kHitDecayFx, V, "The spiral throbs on each hit (Pulse, Pulse Decay)."},
    {FX_HYPNO, 1, "swell", "hypno", "Swell", L, LV, kEnv, V, "The spiral breathes."},
    {FX_RINGS, 0, "pulse", "hypno_rings", "Pulse", F, HT, kHitDecayFx, V, "The rings expand on each hit."},
    {FX_CHECKER, 0, "pulse", "checker_tunnel", "Pulse", F, HT, kHitDecayFx, V, "The walls bulge on each hit."},
    {FX_CHECKER, 1, "swell", "checker_tunnel", "Swell", L, LV, kEnv, V, "The walls breathe."},
    {FX_GRADIENT_MAP, 0, "heat", "gradient_map", "Heat", L, LV, kEnv, V, "Heats the gradient and widens the spread."},
    {FX_GRADIENT_MAP, 1, "pulse", "gradient_map", "Pulse", F, HT, kEnv, V, "Pushes the gradient along on each hit."},
    {FX_MASK_GLOW, 0, "pulse", "mask_glow", "Pulse", F, HT, kEnv, V, "The halo flares on each hit."},
    {FX_MASK_GLOW, 1, "swell", "mask_glow", "Swell", L, LV, kEnv, V, "The halo grows."},
    {FX_DEPTH_FOG, 0, "thicken", "depth_fog", "Thicken", L, LV, kEnv, V, "Thickens the fog."},
    {FX_DEPTH_FOG, 1, "roll_in", "depth_fog", "Roll In", F, HT, kEnv, V, "The fog rolls in nearer on each hit."},
    {FX_DEPTH_PARALLAX, 0, "deepen", "depth_parallax", "Deepen", L, LV, kEnv, V, "Deepens the parallax."},
    {FX_DEPTH_PARALLAX, 1, "pulse", "depth_parallax", "Pulse", F, HT, kEnv, V, "The camera lunges in on each hit."},
    // ── Masks and layers ──
    {kAudioMask0 + 0, 0, "swell", "mask1", "Swell", L, LV, kEnv, V, "Swells the shape (with React)."},
    {kAudioMask0 + 0, 1, "pulse", "mask1", "Pulse", F, HT, kEnv, V, "Pulses the shape and opens the key (with React)."},
    {kAudioMask0 + 0, 2, "wobble", "mask1", "Wobble", F, LV, kEnv, V, "Deforms the portal's rim (with React)."},
    {kAudioMask0 + 1, 0, "swell", "mask2", "Swell", L, LV, kEnv, V, "Swells the shape (with React)."},
    {kAudioMask0 + 1, 1, "pulse", "mask2", "Pulse", F, HT, kEnv, V, "Pulses the shape and opens the key (with React)."},
    {kAudioMask0 + 1, 2, "wobble", "mask2", "Wobble", F, LV, kEnv, V, "Deforms the portal's rim (with React)."},
    {kAudioMask0 + 2, 0, "swell", "mask3", "Swell", L, LV, kEnv, V, "Swells the shape (with React)."},
    {kAudioMask0 + 2, 1, "pulse", "mask3", "Pulse", F, HT, kEnv, V, "Pulses the shape and opens the key (with React)."},
    {kAudioMask0 + 2, 2, "wobble", "mask3", "Wobble", F, LV, kEnv, V, "Deforms the portal's rim (with React)."},
    {kAudioLayer0 + 0, 0, "swell", "layer1", "Swell", L, LV, kEnv, V, "Pulses the opacity (with React)."},
    {kAudioLayer0 + 0, 1, "pulse", "layer1", "Pulse", F, HT, kEnv, V, "Pulses the opacity and size (with React)."},
    {kAudioLayer0 + 1, 0, "swell", "layer2", "Swell", L, LV, kEnv, V, "Pulses the opacity (with React)."},
    {kAudioLayer0 + 1, 1, "pulse", "layer2", "Pulse", F, HT, kEnv, V, "Pulses the opacity and size (with React)."},
    // ── Stage effects ──
    {kAudioDatamosh, 0, "start_on", "datamosh", "Start on", F, HT, kEnv, T,
     "The hits that start a mosh."},
    {kAudioDatamosh, 1, "also_start_on", "datamosh", "Also start on", kSourceOff, HT, kEnv, T,
     "More hits that start a mosh. With Style on Both, these bloom and the others melt."},
    {kAudioDatamosh, 2, "surge", "datamosh", "Surge on", F, HT, kEnv, T,
     "The hits that jolt the smear (with the Motion Surge slider)."},
    {kAudioDatamosh, 3, "slam", "datamosh", "Slam on", L, AC, kEnv, T,
     "Big moments (accents by default) that shove the picture hardest (with the Motion Surge slider)."},
    {kAudioDatamosh, 4, "jitter", "datamosh", "Jitter on", C, HT, kEnv, T,
     "The hits that shake the blocks (with the Block Jitter slider)."},
    {kAudioDatamosh, 5, "loudness", "datamosh", "Loudness from", F, LV, kEnv, V,
     "How loud the music is: louder hits give longer, stronger moshes."},
    {kAudioDatamosh, 6, "drift", "datamosh", "Drift from", L, LV, kEnv, V,
     "What drives the drift (with the Drift slider)."},
    {kAudioDatamosh, 7, "beat", "datamosh", "Beats from", F, HT, kEnv, T,
     "The hits counted as beats, for Duration in beats and End on downbeat."},
    {kAudioPixelSort, 0, "swell", "pixel_sort", "Swell", L, LV, kEnv, V, "Widens the range that sorts."},
    {kAudioPixelSort, 1, "pulse", "pixel_sort", "Pulse", F, HT, kEnv, V, "Widens the range and lengthens the runs on each hit."},
    {kAudioPixelSort, 2, "break", "pixel_sort", "Break", F, HT, kEnv, T, "Each of these hits breaks the runs anew."},
    {kAudioSlitScan, 0, "swell", "slit_scan", "Swell", L, LV, kEnv, V, "Deepens the delay."},
    {kAudioSlitScan, 1, "pulse", "slit_scan", "Pulse", F, HT, kEnv, V, "Deepens the delay on each hit."},
    {kAudioDof, 0, "rack", "depth_of_field", "Rack", F, HT, kEnv, V, "Pulls the focus to Rack To on each hit."},
    {kAudioGlass, 0, "loudness", "stained_glass", "Loudness", F, LV, kEnv, V, "Lamp brightness and how fast the smoke rises."},
    {kAudioGlass, 1, "swell", "stained_glass", "Swell", L, LV, kEnv, V, "Lamp brightness and how much smoke pours in."},
    {kAudioGlass, 2, "shimmer", "stained_glass", "Shimmer", HM, LV, kEnv, V, "Turbulence of the smoke."},
    {kAudioGlass, 3, "pulse", "stained_glass", "Pulse", F, HT, kEnv, V, "A flash and a burst of smoke on each hit."},
    {kAudioWatercolor, 0, "swell", "watercolor", "Swell", L, LV, kEnv, V, "Stirs the paint."},
    {kAudioWatercolor, 1, "pulse", "watercolor", "Pulse", F, HT, kEnv, V, "Drops water into the paint on each hit."},
    {kAudioHud, 0, "pulse", "hud", "Pulse", F, HT, kEnv, V, "Flashes, flickers and glitches on each hit (with Music)."},
    {kAudioHud, 1, "count", "hud", "Count", F, HT, kEnv, T, "Hits counted by the readout; each types a burst."},
    {kAudioSplats, 0, "loudness", "splats", "Loudness", F, LV, kEnv, V, "Opacity of the Gaussians."},
    {kAudioSplats, 1, "swell", "splats", "Swell", L, LV, kEnv, V, "Swells the Gaussians."},
    {kAudioSplats, 2, "colour", "splats", "Colour", B, LV, kEnv, V, "Turns the colours."},
    {kAudioSplats, 3, "pulse", "splats", "Pulse", F, HT, kEnv, V, "Swells them and brightens the colours on each hit."},
    {kAudioSplats, 4, "scatter", "splats", "Scatter", F, HT, 0.45f, V, "Scatters the Gaussians on each hit."},
    {kAudioScene, 0, "pulse", "scene_3d", "Pulse", F, HT, 0.075f, V, "With Pulse and Emissive: the model swells and glows on each hit."},
    {kAudioScene, 1, "shake", "scene_3d", "Shake", F, HT, kEnv, T, "Hits that jolt the camera (Camera Shake)."},
    {kAudioScene, 2, "roughness", "scene_3d", "Roughness", H, LV, kEnv, V, "Makes the surfaces glossy (with Roughness)."},
    {kAudioScene, 3, "clouds", "scene_3d", "Clouds", F, LV, kEnv, V, "Cloud coverage and density (their Auto)."},
    {kAudioShuffle, 0, "energy", "shuffle", "Energy", F, LV, kEnv, V, "Loudness that lets glitches through (Energy Link)."},
    {kAudioShuffle, 1, "switch", "shuffle", "Switch On", F, HT, kEnv, T, "Hits that switch to another asset."},
    {kAudioShuffle, 2, "switch_level", "shuffle", "Switch Level", C, LV, kEnv, V,
     "Also switches when this level passes the Sensitivity threshold."},
    {kAudioShuffle, 3, "glitch", "shuffle", "Glitch On", C, HT, kEnv, T, "Hits that make a glitch more likely."},
    {kAudioSpin, 0, "pace", "spin", "Pace", F, LV, kEnv, V,
     "Loudness that speeds up every spin and flow (Hypnosis, rings, masks, gradient, ...)."},
    {kAudioSpin, 1, "push", "spin", "Push", F, HT, kEnv, V, "A push forward on each hit."},
    {kAudioParticles, 0, "loudness", "particles", "Loudness", F, LV, kEnv, V, "Turbulence and drift."},
    {kAudioParticles, 1, "swell", "particles", "Swell", L, LV, kEnv, V, "Field strength and spawn rate."},
    {kAudioParticles, 2, "pulse", "particles", "Pulse", F, HT, kHitFrame, V, "Bursts and spikes on each hit."},
    {kAudioParticles, 3, "shimmer", "particles", "Shimmer", H, LV, kEnv, V, "Fine ripples and detail."},
};
const int kAudioRoleCount = int(std::size(kAudioRoles));

const AudioRoleSpec* FindAudioRole(int row, int slot) {
    for (const AudioRoleSpec& r : kAudioRoles)
        if (r.row == row && r.slot == slot) return &r;
    return nullptr;
}

void DefaultAudioPicks(AudioPick (&picks)[kAudioRows][kAudioSlots]) {
    for (auto& row : picks)
        for (AudioPick& p : row) p = AudioPick{float(kSourceOff), float(kSignalLevel), 1.f};
    for (const AudioRoleSpec& r : kAudioRoles)
        picks[r.row][r.slot] = AudioPick{float(r.source), float(r.signal), 1.f};
}

EffectParams::EffectParams() { DefaultAudioPicks(audio_picks); }

AudioValue EvaluatePick(const AudioAnalysis& a, const AudioPick& pick, float t, float decay) {
    AudioValue v;
    const int src = int(pick.source), sig = int(pick.signal);
    if (a.empty() || a.fps <= 0.f || src < 0 || src >= kAudioSourceCount) return v;
    const int cur = a.frame_for_time(t);
    if (sig == kSignalLevel) {
        v.value = pick.amount * a.frames[size_t(cur)].level[src];
        return v;
    }
    const int k = sig == kSignalAccent ? 1 : 0;
    if (a.last_event[src][k].size() != a.frames.size()) return v;
    const int last = a.last_event[src][k][size_t(cur)];
    v.count = float(a.event_count[src][k][size_t(cur)]);
    if (last < 0) return v;
    v.event    = float(last);
    v.strength = a.frames[size_t(last)].strength[src];
    if (last > 0) {
        const int before = a.last_event[src][k][size_t(last - 1)];
        if (before >= 0) v.period = float(last - before) / a.fps;
    }
    if (decay <= 0.f) {
        v.value = last == cur ? pick.amount : 0.f;
    } else {
        const float since = std::max(0.f, t - float(last) / a.fps);
        v.value = pick.amount * std::exp(-since / std::max(0.01f, decay));
    }
    return v;
}

// The Decay slider of an effect whose hit envelope has its own (kHitDecayFx).
static float EffectDecay(const EffectParams& p, int row) {
    switch (row) {
    case FX_TV:      return p.tv_decay;
    case FX_HYPNO:   return p.hypno_decay;
    case FX_RINGS:   return p.rings_decay;
    case FX_CHECKER: return p.checker_decay;
    default:         return kEnv;
    }
}

void EvaluateAudio(const AudioAnalysis& a, float t, EffectParams& p) {
    for (auto& row : p.audio)
        for (AudioValue& v : row) v = AudioValue{};
    for (const AudioRoleSpec& r : kAudioRoles) {
        const float decay = r.decay == kHitDecayFx ? EffectDecay(p, r.row) : r.decay;
        p.audio[r.row][r.slot] = EvaluatePick(a, p.audio_picks[r.row][r.slot], t, decay);
    }
}

} // namespace kaos::reactor
