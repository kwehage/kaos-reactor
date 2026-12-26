#pragma once

#include <cstddef>

namespace kaos::reactor {

enum EffectIndex : int {
    FX_WAVE = 0,
    FX_DISPLACEMENT,
    FX_PERLIN,
    FX_BARREL,
    FX_RIPPLE,
    FX_POLAR,
    FX_KALEIDOSCOPE,
    FX_PIXELATE,
    FX_ZOOM,
    FX_HUE_SHIFT,
    FX_SATURATION,
    FX_BRIGHTNESS,
    FX_POSTERIZE,
    FX_SOLARIZE,
    FX_DUOTONE,
    FX_CHANNEL_SWAP,
    FX_GLOW,
    FX_EDGE_GLOW,
    FX_EMBOSS,
    FX_MORPH,
    FX_SCANLINES,
    FX_VIGNETTE,
    FX_CHROMATIC,
    FX_FILM_GRAIN,
    FX_GLITCH,
    FX_TRAILS,
    FX_TWIST,
    FX_SHATTER,
    FX_MIRROR,
    FX_TUNNEL,
    FX_JULIA,
    FX_BURNING_SHIP,
    FX_NEWTON,
    FX_VORONOI,
    FX_INVERT,
    FX_GREYSCALE,
    FX_TV,
    FX_HYPNO,
    FX_RINGS,
    FX_CHECKER,
    FX_MELT,
    FX_BLEED,
    FX_GRADIENT_MAP,
    FX_LUT,
    FX_MASK_GLOW,
    FX_SLICES,
    FX_COUNT
};

// Slots in EffectUBO::effect_order (the count plus one per effect) and in the
// per-effect compositing arrays.
inline constexpr int kMaxEffectOrder = 48;
inline constexpr int kMaskCount      = 3;
inline constexpr int kGradientStops  = 8;

// Blend modes for an effect over the picture it is applied to (and for layers).
enum BlendMode {
    kBlendNormal = 0,
    kBlendScreen,
    kBlendAdd,
    kBlendMultiply,
    kBlendDifference,
    kBlendOverlay,
    kBlendSoftLight,
    kBlendCount
};

// Mask shapes. Every effect can be limited to one of the masks (see
// EffectParams::fx_mask); the Gradient Map can colour by the distance from its edge,
// and Mask Glow draws a halo around it.
enum MaskShape {
    kMaskOff = 0,
    kMaskPortal,      // a circle deformed by flowing noise: an organic portal
    kMaskCircle,
    kMaskRing,
    kMaskLuma,        // a luminance key: the picture's brightness between Low and High
    kMaskImageEdges,  // the picture's own edges
    kMaskFrameEdge,   // a border around the frame
    kMaskLumaDepth,   // pseudo-depth: smoothed brightness, near at Luma Low, far at Luma High
    kMaskModelDepth,  // depth from the Depth Anything model (computed per clip), near at Low
    kMaskShapeCount
};

struct MaskParams {
    float shape{0.f};        // MaskShape
    float cx{0.5f};          // centre, as a fraction of the frame
    float cy{0.5f};
    float radius{0.3f};      // fraction of the frame height
    float width{0.08f};      // ring and border width; edge threshold for Image Edges
    float softness{0.04f};   // edge falloff
    float noise{0.4f};       // portal: how far the noise deforms the edge
    float noise_scale{0.4f}; // portal: size of the noise lobes (high = finer)
    float speed{0.3f};       // portal: how fast the noise flows
    float react{0.5f};       // how much the bass swells the shape and beats pulse it
    float luma_lo{0.55f};    // luminance key range
    float luma_hi{1.f};
    float glow{0.6f};        // Mask Glow: halo strength
    float glow_width{0.3f};  // Mask Glow: halo reach
    float fringe{0.5f};      // Mask Glow: chromatic, iridescent fringe
    float glow_hue{0.07f};   // Mask Glow: halo colour
    float glow_sat{0.8f};
    float phase{0.f};        // runtime: integrated noise flow
};

// An overlay layer: image or video clips on their own lane, drawn over the main
// media with their own framing, mask, blend mode and opacity.
inline constexpr int kOverlayLayers = 2;

struct LayerParams {
    float enabled{0.f};
    float x{0.5f};          // centre, as a fraction of the frame
    float y{0.5f};
    float zoom{1.f};
    float rotate{0.f};      // degrees
    float spin{0.f};        // degrees per second
    float opacity{1.f};
    float react{0.f};       // how much the bass and beats pulse its opacity and size
    float blend{0.f};       // BlendMode
    float mask{0.f};        // 0 none, 1..kMaskCount
    float mask_invert{0.f};
    float over{0.f};        // 0 below the effects (they apply to it), 1 over them
    float fit{0.f};         // 0 fills the frame, 1 shows all of it
    float angle{0.f};       // runtime: rotate + integrated spin, radians
    float fade{1.f};        // runtime: the clip's fade in and out
};

// These occupy a slot in the effect order but are separate stages, not part of
// image.frag: the order is split around them (see PreviewWidget::finish_scene).
// In their default order, after every other effect.
inline constexpr int FX_STAINED_GLASS = 1000;
inline constexpr int FX_AMP_SHAKE     = 1001;
inline constexpr int FX_WATERCOLOR    = 1002;
inline constexpr int FX_DATAMOSH      = 1003;
inline constexpr int FX_PIXEL_SORT    = 1004;
inline constexpr int FX_SLIT_SCAN     = 1005;
inline constexpr int kStageEffects[]  = {FX_WATERCOLOR, FX_DATAMOSH, FX_PIXEL_SORT, FX_SLIT_SCAN,
                                         FX_STAINED_GLASS, FX_AMP_SHAKE};

inline constexpr bool is_uv_warp(int fx) {
    return fx == FX_WAVE || fx == FX_DISPLACEMENT || fx == FX_PERLIN ||
           fx == FX_BARREL || fx == FX_RIPPLE || fx == FX_POLAR ||
           fx == FX_KALEIDOSCOPE || fx == FX_PIXELATE || fx == FX_ZOOM ||
           fx == FX_TWIST || fx == FX_SHATTER || fx == FX_MIRROR ||
           fx == FX_TUNNEL || fx == FX_JULIA || fx == FX_BURNING_SHIP ||
           fx == FX_NEWTON || fx == FX_SLICES;
}

inline constexpr int kDefaultWarpOrder[] = {
    FX_JULIA, FX_BURNING_SHIP, FX_NEWTON,
    FX_BARREL, FX_ZOOM, FX_WAVE, FX_DISPLACEMENT, FX_PERLIN, FX_RIPPLE, FX_POLAR,
    FX_TWIST, FX_SHATTER, FX_MIRROR, FX_TUNNEL,
    FX_PIXELATE, FX_KALEIDOSCOPE, FX_SLICES,
};

inline constexpr int kDefaultColorOrder[] = {
    FX_GLITCH, FX_CHROMATIC, FX_TV, FX_HYPNO, FX_RINGS, FX_CHECKER, FX_MELT, FX_BLEED,
    FX_HUE_SHIFT, FX_SATURATION, FX_BRIGHTNESS, FX_POSTERIZE, FX_SOLARIZE,
    FX_INVERT, FX_GREYSCALE,
    FX_DUOTONE, FX_CHANNEL_SWAP, FX_GLOW, FX_EDGE_GLOW, FX_EMBOSS,
    FX_MORPH, FX_VORONOI, FX_SCANLINES, FX_VIGNETTE, FX_FILM_GRAIN,
    FX_GRADIENT_MAP, FX_LUT, FX_MASK_GLOW,
    FX_TRAILS,
};

struct EffectParams {
    float zoom_intensity{0.0f};
    float wave_intensity{0.0f};
    float hue_shift_intensity{0.0f};
    float glitch_intensity{0.0f};
    float glow_intensity{0.0f};
    float displacement_intensity{0.0f};
    float perlin_intensity{0.0f};
    float warp_scale{1.0f};
    float brightness_intensity{0.0f};
    float saturation_intensity{0.0f};
    float vignette_intensity{0.0f};
    float chromatic_intensity{0.0f};
    float film_grain_intensity{0.0f};
    float pixelate_intensity{0.0f};
    float edge_glow_intensity{0.0f};
    float morph_intensity{0.0f};
    float barrel_intensity{0.0f};
    float kaleidoscope_intensity{0.0f};
    float polar_intensity{0.0f};
    float ripple_intensity{0.0f};
    float posterize_intensity{0.0f};
    float solarize_intensity{0.0f};
    float channel_swap_intensity{0.0f};
    float duotone_intensity{0.0f};
    float emboss_intensity{0.0f};
    float scanline_intensity{0.0f};
    float feedback_intensity{0.0f};

    float zoom_feedback{0.0f};
    float wave_feedback{0.0f};
    float hue_shift_feedback{0.0f};
    float glitch_feedback{0.0f};
    float glow_feedback{0.0f};
    float displacement_feedback{0.0f};
    float perlin_feedback{0.0f};
    float brightness_feedback{0.0f};
    float saturation_feedback{0.0f};
    float vignette_feedback{0.0f};
    float chromatic_feedback{0.0f};
    float film_grain_feedback{0.0f};
    float pixelate_feedback{0.0f};
    float edge_glow_feedback{0.0f};
    float morph_feedback{0.0f};
    float barrel_feedback{0.0f};
    float kaleidoscope_feedback{0.0f};
    float polar_feedback{0.0f};
    float ripple_feedback{0.0f};
    float posterize_feedback{0.0f};
    float solarize_feedback{0.0f};
    float channel_swap_feedback{0.0f};
    float duotone_feedback{0.0f};
    float emboss_feedback{0.0f};
    float scanline_feedback{0.0f};

    float julia_intensity{0.0f};
    float julia_feedback{0.0f};
    float julia_cx{-0.7f};
    float julia_cy{0.27f};
    float julia_scale{0.5f};
    float burning_ship_intensity{0.0f};
    float burning_ship_feedback{0.0f};
    float burning_ship_scale{0.5f};
    float newton_intensity{0.0f};
    float newton_feedback{0.0f};
    float newton_scale{0.5f};

    float twist_intensity{0.0f};
    float twist_feedback{0.0f};
    float shatter_intensity{0.0f};
    float shatter_feedback{0.0f};
    float mirror_intensity{0.0f};
    float mirror_feedback{0.0f};
    float tunnel_intensity{0.0f};
    float tunnel_feedback{0.0f};

    float voronoi_intensity{0.0f};
    float voronoi_feedback{0.0f};
    float voronoi_density{0.4f};   // 0–1 → cell count
    float voronoi_mode{0.0f};      // 0 random, 1 image (raw), 2 image (composite)
    float voronoi_edge{0.0f};      // 0 filled cells → 1 strong dark borders
    float voronoi_motion{0.5f};    // 0 static → 1 fast drift + strong audio reactivity

    float invert_intensity{0.0f};
    float invert_feedback{0.0f};
    float greyscale_intensity{0.0f};
    float greyscale_feedback{0.0f};
    float greyscale_contrast{1.0f};  // 0 flat grey → 1 neutral → 2 high contrast

    float tv_intensity{0.0f};
    float tv_feedback{0.0f};
    float tv_reactivity{0.75f};  // 0 = constant interference → 1 = clean when silent, worst when loud
    float tv_beat{0.7f};         // 0 = beats ignored → 1 = heavy reception loss on every beat
    float beat_env{0.f};      // runtime: 1 on a beat, decays; set per frame by App
    float splat_scatter_env{0.f};  // runtime: slower beat envelope for the splat scatter

    float hypno_intensity{0.0f};
    float hypno_feedback{0.0f};
    float hypno_overlay{0.6f};   // 0 = swirl only → 1 = strong black spiral bands
    float hypno_arms{4.0f};      // integer spiral arm count
    float hypno_twist{0.5f};     // 0 loose → 1 tightly wound
    float hypno_speed{0.4f};     // CPU-only: [-1,1] spin rate (sign = direction)
    float hypno_phase{0.f};      // runtime: integrated spin in turns, mod 4
    float hypno_pulse{0.7f};     // 0 = no beat pulse → 1 = big expanding throb per beat
    float hypno_decay{0.12f};    // CPU-only: beat pulse decay time constant, seconds
    float hypno_beat_env{0.f};   // runtime: beat envelope using hypno_decay

    float tv_decay{0.12f};       // CPU-only: Bad TV beat-hit decay time constant, seconds
    float tv_beat_env{0.f};      // runtime: beat envelope using tv_decay

    float rings_intensity{0.0f};
    float rings_feedback{0.0f};
    float rings_overlay{0.7f};   // band strength
    float rings_count{10.f};     // integer ring count, 3–32
    float rings_offset{0.4f};    // how far each ring's rotation axis sits off-centre
    float rings_drift{0.3f};     // slow wander of the pivot and the offsets
    float rings_speed{0.3f};     // CPU-only: [-1,1] orbit rate
    float rings_phase{0.f};      // runtime: integrated orbit in turns (unwrapped)
    float rings_pulse{0.6f};
    float rings_decay{0.15f};    // CPU-only: pulse decay time constant, seconds
    float rings_beat_env{0.f};   // runtime: beat envelope using rings_decay
    float rings_seed{0.f};       // re-rolls the per-ring random axes

    float checker_intensity{0.0f};
    float checker_feedback{0.0f};
    float checker_overlay{0.75f};  // check contrast
    float checker_segments{12.f};  // checks around the tunnel (rounded to even in shader)
    float checker_depth{0.4f};     // check density along the tunnel
    float checker_twist{0.f};      // [-1,1] spiral twist with depth
    float checker_curve{0.3f};     // tunnel bend / centre sway
    float checker_fog{0.5f};       // darkness toward the vanishing point
    float checker_speed{0.4f};     // CPU-only: [-1,1] fly-through rate
    float checker_phase{0.f};      // runtime: integrated travel (unwrapped)
    float checker_pulse{0.7f};
    float checker_decay{0.12f};    // CPU-only: pulse decay time constant, seconds
    float checker_beat_env{0.f};   // runtime: beat envelope using checker_decay

    float melt_intensity{0.0f};
    float melt_feedback{0.0f};
    float melt_size{0.4f};      // 0 fine -> 1 huge pixel blocks
    float melt_smear{0.5f};     // how far streaks run down the screen
    float melt_density{0.5f};   // streaks per column
    float melt_speed{0.5f};     // CPU-only: [0,1] drip rate
    float melt_phase{0.f};      // runtime: integrated drip progress (unwrapped)

    float bleed_intensity{0.0f};
    float bleed_feedback{0.0f};
    float bleed_sens{0.5f};     // how faint an edge still bleeds
    float bleed_length{0.7f};   // how far runs reach down the screen
    float bleed_width{0.3f};    // width of each run
    float bleed_ink{0.4f};      // 0 picture colour -> 1 dark saturated ink
    float bleed_speed{0.4f};    // CPU-only: [0,1] flow rate
    float bleed_phase{0.f};     // runtime: integrated flow (unwrapped)

    // Stained glass stage (see stained_glass.h; not part of EffectUBO). Lengths are
    // in viewport heights, angles in degrees.
    float glass_light{0.6f};         // lamp brightness
    float glass_light_react{0.7f};   // 0 steady -> 1 fully driven by the music
    float glass_x{0.f};
    float glass_y{0.6f};
    float glass_distance{1.2f};      // behind the glass
    float glass_pan{0.f};
    float glass_tilt{-25.f};
    float glass_cone{40.f};
    float glass_softness{0.15f};      // lamp size: blurs the beams as they travel
    float glass_threshold{0.25f};    // darkest tone that still lets light through
    float glass_saturation{1.4f};
    float glass_backlight{0.7f};     // 0 plain picture -> 1 lit only from behind
    float glass_density{0.5f};
    float glass_haze{0.35f};
    float glass_rise{0.5f};
    float glass_turbulence{0.4f};
    float glass_fade{0.35f};
    float glass_wind{0.f};
    float glass_ambient{0.1f};
    float glass_smoke_react{0.6f};

    // Amp shake stage (see camera_shake.h; not part of EffectUBO).
    float shake_intensity{0.5f};
    float shake_ripple{0.35f};      // 0 whole picture moves as one -> 1 many bends
    float shake_blur{0.25f};
    float shake_angle{30.f};        // degrees, 0 = sideways, 90 = up and down
    float shake_resonance{0.5f};    // 0 follows all bass -> 1 rings on certain notes

    // Watercolor stage (see watercolor.h; not part of EffectUBO).
    float paint_brush{0.35f};
    float paint_wetness{0.7f};
    float paint_follow{0.35f};      // how fast the paint catches up with the picture
    float paint_blooms{0.5f};       // colour carried by the drops on the beat
    float paint_edges{0.4f};
    float paint_paper{0.15f};
    float paint_pigment{1.f};
    float paint_coverage{1.f};      // 0 = blank paper
    float paint_react{0.6f};

    // Datamosh stage (see datamosh.h; not part of EffectUBO).
    float mosh_mode{0.f};           // 0 I-frame drop, 1 P-frame hold, 2 both
    float mosh_trigger{0.f};        // 0 beats, 1 onsets, 2 beats and onsets, 3 media cuts only,
                                    // 4 hits, 5 kicks, 6 chugs
    float mosh_accent{0.f};         // what lurches the vectors: 0 beats, 1 kicks, 2 chugs, 3 kicks and chugs
    float mosh_style{0.f};          // 0 melt, 1 pull, 2 bloom wipe, 3 block reveal, 4 glitch cut, 5 random
    float mosh_cuts{1.f};           // 1 = cuts between media items are moshed transitions
    float mosh_chance{0.7f};        // share of triggers that drop / hold
    float mosh_hold{1.5f};          // seconds before the clean keyframe
    float mosh_block{16.f};         // macroblock size, pixels of a 1080-line picture
    float mosh_vectors{1.f};        // motion vector gain
    float mosh_residual{0.15f};     // how much of the new picture the residual carries
    float mosh_intra{0.2f};         // how readily badly predicted blocks are coded fresh
    float mosh_push{0.3f};          // music vector field (moves still pictures)
    float mosh_compression{0.4f};   // residual quantisation, chroma block size
    float mosh_reveal{0.5f};        // share of the episode spent bringing the picture back
    float mosh_sustain{0.3f};       // loud passages hold the mosh
    float mosh_react{0.6f};
    float mosh_length_mode{1.f};    // 0 Hold seconds, 1 a number of beats
    float mosh_beats{4.f};          // beats a mosh lasts (beat length mode)
    float mosh_bar{1.f};            // 1 = the clean keyframe waits for the next bar
    float mosh_kick{0.7f};          // each beat lurches the vectors
    float mosh_snare{0.5f};         // onsets jitter the blocks and flash the residual
    float mosh_beat_id{-1.f};       // runtime: analysis frame of the last beat
    float mosh_onset_id{-1.f};      // runtime: analysis frame of the last onset
    float mosh_frame{0.f};          // runtime: analysis frame now
    float mosh_fps{60.f};           // runtime: analysis frames per second
    float mosh_beat_count{0.f};     // runtime: beats up to now
    float mosh_beat_period{0.5f};   // runtime: seconds between the last two beats
    float mosh_onset_strength{0.f}; // runtime: spectral flux of the last onset
    float mosh_kick_id{-1.f};       // runtime: analysis frames of the last kick, chug and hit
    float mosh_chug_id{-1.f};
    float mosh_hit_id{-1.f};
    float mosh_kick_strength{0.f};
    float mosh_chug_strength{0.f};

    // Masks and per-effect compositing. fx_mask: 0 = no mask, 1..kMaskCount =
    // that mask; the effect is then applied only inside it (outside with
    // fx_mask_invert), blended over the picture with fx_blend (BlendMode) at
    // fx_opacity. Indexed by effect id.
    MaskParams masks[kMaskCount]{};
    float mask_view{0.f};   // 1..kMaskCount: show that mask over the picture (for setting it up); kMaskCount + 1: all of them
    float fx_mask[kMaxEffectOrder]{};
    float fx_mask_invert[kMaxEffectOrder]{};
    float fx_blend[kMaxEffectOrder]{};
    float fx_opacity[kMaxEffectOrder]{};   // 0 = fully applied (stored as 1 - opacity)

    // Gradient map: luminance (or distance from a mask edge) looked up in a
    // multi-stop gradient. Stops are r, g, b, position.
    float grad_intensity{0.f};
    float grad_feedback{0.f};
    float grad_source{0.f};      // 0 luminance, 1..kMaskCount: distance from that mask's edge
    float grad_spread{0.3f};     // reach of the edge distance, fraction of the frame height
    float grad_luma{0.3f};       // with a mask source: how much the picture's luminance adds
    float grad_cycle_speed{0.f}; // how fast the gradient scrolls through the picture
    float grad_cycle{0.f};       // runtime: scroll phase (integrated with the music)
    float grad_react{0.5f};      // beats push the gradient along, bass heats it
    float grad_stop_count{2.f};
    float grad_stops[kGradientStops][4]{{0.f, 0.f, 0.f, 0.f}, {1.f, 1.f, 1.f, 1.f}};

    // 3D LUT (.cube) colour grade.
    float lut_intensity{0.f};
    float lut_feedback{0.f};

    // Mask Glow: a halo with a chromatic fringe around a mask's edge.
    float mask_glow_intensity{0.f};
    float mask_glow_feedback{0.f};
    float mask_glow_mask{1.f};   // 1..kMaskCount

    LayerParams layers[kOverlayLayers]{};

    // Strip Offset: the frame cut into strips that slide sideways on the beat.
    float slice_intensity{0.f};
    float slice_feedback{0.f};
    float slice_count{0.3f};       // 4 to 64 strips
    float slice_direction{0.f};    // 0 horizontal strips, 1 vertical
    float slice_react{0.7f};
    float slice_seed{0.f};         // runtime: the beat count, so strips move anew each beat

    // Pixel Sort (a stage effect).
    float sort_amount{1.f};
    float sort_low{0.35f};         // key range that sorts
    float sort_high{1.f};
    float sort_key{0.f};           // 0 brightness, 1 hue, 2 saturation
    float sort_direction{0.f};     // 0 rows, 1 columns
    float sort_reverse{0.f};
    float sort_length{0.5f};       // longest run, as a share of the line
    float sort_react{0.6f};

    // Slit-Scan (a stage effect).
    float scan_amount{1.f};
    float scan_delay{0.5f};        // share of SlitScan::kMaxDelay
    float scan_mode{0.f};          // 0 rows, 1 columns, 2 radial, 3 brightness, 4 waves
    float scan_reverse{0.f};
    float scan_react{0.5f};
    float scan_waves{0.3f};

    // HUD overlay (drawn over everything; see Hud).
    float hud_opacity{0.85f};
    float hud_size{0.3f};          // text size
    float hud_x{0.06f};            // text block, as a fraction of the frame
    float hud_y{0.14f};
    float hud_typing{0.4f};        // typing speed
    float hud_flicker{0.3f};
    float hud_react{0.5f};         // how much beats flash it and hits glitch it
    float hud_grid{0.f};           // 0 = "+" marks in the corners only, up to a dense grid
};

// Mirror of the GLSL std140 UBO in image.frag — layout must match exactly.
struct EffectUBO {
    float rms{0.f};
    float bass{0.f};
    float mid{0.f};
    float treble{0.f};
    float spectral_centroid{0.f};
    float spectral_flux{0.f};
    float time{0.f};
    float beat{0.f};
    float onset{0.f};
    float zoom_intensity{0.f};
    float wave_intensity{0.f};
    float hue_shift_intensity{0.f};
    float glitch_intensity{0.f};
    float glow_intensity{0.f};
    float displacement_intensity{0.f};
    float perlin_intensity{0.f};
    float image_ar{1.f};    // source image width / height
    float viewport_ar{1.f}; // export resolution width / height
    float pan_x{0.f};
    float pan_y{0.f};
    float zoom_scale{1.f};
    float warp_scale{1.f};
    float brightness_intensity{0.f};
    float saturation_intensity{0.f};
    float vignette_intensity{0.f};
    float chromatic_intensity{0.f};
    float film_grain_intensity{0.f};
    float pixelate_intensity{0.f};
    float edge_glow_intensity{0.f};
    float morph_intensity{0.f};
    float barrel_intensity{0.f};
    float kaleidoscope_intensity{0.f};
    float polar_intensity{0.f};
    float ripple_intensity{0.f};
    float posterize_intensity{0.f};
    float solarize_intensity{0.f};
    float channel_swap_intensity{0.f};
    float duotone_intensity{0.f};
    float emboss_intensity{0.f};
    float scanline_intensity{0.f};
    float feedback_intensity{0.f};
    float cinematic_zoom{1.f};
    float cinematic_pan_x{0.f};
    float cinematic_pan_y{0.f};
    // Normalized viewport rect within scene_texture_ for feedback UV correction.
    float fb_uv_offset_x{0.f};
    float fb_uv_offset_y{0.f};
    float fb_uv_scale_x{1.f};
    float fb_uv_scale_y{1.f};
    // Per-effect feedback blend (0 = base image, 1 = previous frame).
    float zoom_feedback{0.f};
    float wave_feedback{0.f};
    float hue_shift_feedback{0.f};
    float glitch_feedback{0.f};
    float glow_feedback{0.f};
    float displacement_feedback{0.f};
    float perlin_feedback{0.f};
    float brightness_feedback{0.f};
    float saturation_feedback{0.f};
    float vignette_feedback{0.f};
    float chromatic_feedback{0.f};
    float film_grain_feedback{0.f};
    float pixelate_feedback{0.f};
    float edge_glow_feedback{0.f};
    float morph_feedback{0.f};
    float barrel_feedback{0.f};
    float kaleidoscope_feedback{0.f};
    float polar_feedback{0.f};
    float ripple_feedback{0.f};
    float posterize_feedback{0.f};
    float solarize_feedback{0.f};
    float channel_swap_feedback{0.f};
    float duotone_feedback{0.f};
    float emboss_feedback{0.f};
    float scanline_feedback{0.f};
    float julia_intensity{0.f};
    float julia_feedback{0.f};
    float julia_cx{-0.7f};
    float julia_cy{0.27f};
    float burning_ship_intensity{0.f};
    float burning_ship_feedback{0.f};
    float newton_intensity{0.f};
    float newton_feedback{0.f};
    float twist_intensity{0.f};
    float twist_feedback{0.f};
    float shatter_intensity{0.f};
    float shatter_feedback{0.f};
    float mirror_intensity{0.f};
    float mirror_feedback{0.f};
    float tunnel_intensity{0.f};
    float tunnel_feedback{0.f};
    float julia_scale{0.5f};
    float burning_ship_scale{0.5f};
    float newton_scale{0.5f};
    // Crossfade between the two source images (u_image / u_image_b): 0 = A only,
    // 1 = B only. Each source is framed independently (aspect + pan/zoom) so a
    // transition never changes size/aspect. Padded to whole vec4s so effect_order
    // stays 16-byte aligned.
    float crossfade{0.f};
    float image_ar_b{1.f};   // source B aspect ratio
    float pan_x_b{0.f};
    float pan_y_b{0.f};
    float zoom_scale_b{1.f};
    float hypno_intensity{0.f};
    float hypno_feedback{0.f};
    float hypno_overlay{0.6f};
    // Voronoi (stained-glass mosaic). Seeds are hash-per-cell (stable) + smooth
    // audio-driven drift, so cells move continuously frame-to-frame.
    float voronoi_intensity{0.f};
    float voronoi_feedback{0.f};
    float voronoi_density{0.4f};
    float voronoi_mode{0.f};
    float voronoi_edge{0.f};
    float voronoi_motion{0.5f};
    float tv_beat{0.7f};      // Bad TV: extra interference burst per beat
    float beat_env{0.f};   // decaying envelope since the last beat (CPU-computed)
    // Invert + greyscale colour effects (8 floats = 2 vec4s, keeps effect_order aligned).
    float invert_intensity{0.f};
    float invert_feedback{0.f};
    float greyscale_intensity{0.f};
    float greyscale_feedback{0.f};
    float greyscale_contrast{1.f};
    float tv_intensity{0.f};
    float tv_feedback{0.f};
    float tv_reactivity{0.75f};
    float hypno_arms{4.f};
    float hypno_twist{0.5f};
    float hypno_phase{0.f};
    float hypno_pulse{0.7f};
    float hypno_beat_env{0.f};   // like beat_env but with the Hypnosis panel's own decay
    float tv_beat_env{0.f};
    float rings_intensity{0.f};
    float rings_feedback{0.f};
    // Hypno rings (8 floats = 2 vec4s).
    float rings_overlay{0.7f};
    float rings_count{10.f};
    float rings_offset{0.4f};
    float rings_drift{0.3f};
    float rings_phase{0.f};
    float rings_pulse{0.6f};
    float rings_beat_env{0.f};
    float rings_seed{0.f};
    // Checker tunnel (12 floats = 3 vec4s).
    float checker_intensity{0.f};
    float checker_feedback{0.f};
    float checker_overlay{0.75f};
    float checker_segments{12.f};
    float checker_depth{0.4f};
    float checker_twist{0.f};
    float checker_curve{0.3f};
    float checker_fog{0.5f};
    float checker_phase{0.f};
    float checker_pulse{0.7f};
    float checker_beat_env{0.f};
    float source_dim{0.f};  // fade of the source images toward black (0 = none, 1 = black)
    // Pixel melt (8 floats = 2 vec4s).
    float melt_intensity{0.f};
    float melt_feedback{0.f};
    float melt_size{0.4f};
    float melt_smear{0.5f};
    float melt_density{0.5f};
    float melt_phase{0.f};
    float y_up{0.f};        // 1 when uv.y = 0 is the bottom of the picture (OpenGL)
    float _melt_pad{0.f};
    // Edge bleed (8 floats = 2 vec4s).
    float bleed_intensity{0.f};
    float bleed_feedback{0.f};
    float bleed_sens{0.5f};
    float bleed_length{0.7f};
    float bleed_width{0.3f};
    float bleed_ink{0.4f};
    float bleed_phase{0.f};
    float _bleed_pad{0.f};
    // 12 vec4s packed: [0] = effect count, [1..count] = effect indices as floats.
    // Access in GLSL: effect_order[slot/4][slot%4]
    float effect_order[kMaxEffectOrder]{};
    // Per effect id: mask slot (0 none), invert, blend mode, opacity.
    float fx_comp[kMaxEffectOrder][4]{};
    // Per mask, 5 vec4s:
    //   shape, cx, cy, radius | width, softness, noise, noise_scale |
    //   phase (noise flow, integrated on the CPU), react, luma_lo, luma_hi |
    //   glow, glow_width, fringe, _ | glow colour rgb, _
    float masks[kMaskCount * 5][4]{};
    float grad_stops[kGradientStops][4]{};
    float grad_cfg[4]{};    // intensity, source, stop count, phase
    float grad_cfg2[4]{};   // spread, luma, react, feedback
    float lut_cfg[4]{};     // intensity, size, feedback, _
    float glow_cfg[4]{};    // Mask Glow intensity, mask, feedback, mask view
    // Per overlay layer:
    //   opacity (with its fade), blend mode, mask (negative: inverted), over |
    //   x, y, zoom, angle | aspect ratio, fit, present, react
    float layer_cfg[kOverlayLayers][4]{};
    float layer_xf[kOverlayLayers][4]{};
    float layer_ext[kOverlayLayers][4]{};
    float slice_cfg[4]{};    // Strip Offset intensity, count, direction, seed
    float slice_cfg2[4]{};   // react, feedback, _, _
    float depth_cfg[4]{};    // Model Depth map present, _, _, _
};
static_assert(sizeof(EffectUBO) == 2176, "EffectUBO size must match GLSL std140 layout");
static_assert(1 + FX_COUNT <= kMaxEffectOrder, "effect_order too small for FX_COUNT");

} // namespace kaos::reactor
