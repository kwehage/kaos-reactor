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
    FX_COUNT
};

// These occupy a slot in the effect order but are separate stages, not part of
// image.frag: the order is split around them (see PreviewWidget::finish_scene).
// In their default order, after every other effect.
inline constexpr int FX_STAINED_GLASS = 1000;
inline constexpr int FX_WATERCOLOR    = 1002;
inline constexpr int kStageEffects[]  = {FX_WATERCOLOR, FX_STAINED_GLASS};

inline constexpr bool is_uv_warp(int fx) {
    return fx == FX_WAVE || fx == FX_DISPLACEMENT || fx == FX_PERLIN ||
           fx == FX_BARREL || fx == FX_RIPPLE || fx == FX_POLAR ||
           fx == FX_KALEIDOSCOPE || fx == FX_PIXELATE || fx == FX_ZOOM ||
           fx == FX_TWIST || fx == FX_SHATTER || fx == FX_MIRROR ||
           fx == FX_TUNNEL || fx == FX_JULIA || fx == FX_BURNING_SHIP ||
           fx == FX_NEWTON;
}

inline constexpr int kDefaultWarpOrder[] = {
    FX_JULIA, FX_BURNING_SHIP, FX_NEWTON,
    FX_BARREL, FX_ZOOM, FX_WAVE, FX_DISPLACEMENT, FX_PERLIN, FX_RIPPLE, FX_POLAR,
    FX_TWIST, FX_SHATTER, FX_MIRROR, FX_TUNNEL,
    FX_PIXELATE, FX_KALEIDOSCOPE,
};

inline constexpr int kDefaultColorOrder[] = {
    FX_GLITCH, FX_CHROMATIC,
    FX_HUE_SHIFT, FX_SATURATION, FX_BRIGHTNESS, FX_POSTERIZE, FX_SOLARIZE,
    FX_DUOTONE, FX_CHANNEL_SWAP, FX_GLOW, FX_EDGE_GLOW, FX_EMBOSS,
    FX_MORPH, FX_SCANLINES, FX_VIGNETTE, FX_FILM_GRAIN,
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

    float beat_env{0.f};      // runtime: 1 on a beat, decays; set per frame by App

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
    // 9 vec4s packed: [0] = effect count, [1..count] = effect indices as floats.
    // Access in GLSL: effect_order[slot/4][slot%4]
    float effect_order[36]{};
};
static_assert(sizeof(EffectUBO) == 512, "EffectUBO size must match GLSL std140 layout");

} // namespace kaos::reactor
