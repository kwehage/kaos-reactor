#version 450
#extension GL_GOOGLE_include_directive : require

layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;

layout(binding = 0) uniform sampler2D u_image;
layout(binding = 2) uniform sampler2D u_feedback;
layout(binding = 3) uniform sampler2D u_image_b;
layout(binding = 4) uniform sampler2D u_voronoi_map;
// 3D LUT as N slices of N x N side by side (blue selects the slice).
layout(binding = 5) uniform sampler2D u_lut;
layout(binding = 6) uniform sampler2D u_layer0;   // overlay layers
layout(binding = 7) uniform sampler2D u_layer1;
layout(binding = 8) uniform sampler2D u_depth;    // Model Depth of the picture (white far)

layout(std140, binding = 1) uniform UBO {
    float time;
    float zoom_intensity;
    float wave_intensity;
    float hue_shift_intensity;
    float glitch_intensity;
    float glow_intensity;
    float displacement_intensity;
    float perlin_intensity;
    float image_ar;
    float viewport_ar;
    float pan_x;
    float pan_y;
    float zoom_scale;
    float warp_scale;
    float brightness_intensity;
    float saturation_intensity;
    float vignette_intensity;
    float chromatic_intensity;
    float film_grain_intensity;
    float pixelate_intensity;
    float edge_glow_intensity;
    float morph_intensity;
    float barrel_intensity;
    float kaleidoscope_intensity;
    float polar_intensity;
    float ripple_intensity;
    float posterize_intensity;
    float solarize_intensity;
    float channel_swap_intensity;
    float duotone_intensity;
    float emboss_intensity;
    float scanline_intensity;
    float feedback_intensity;
    float cinematic_zoom;
    float cinematic_pan_x;
    float cinematic_pan_y;
    float fb_uv_offset_x;
    float fb_uv_offset_y;
    float fb_uv_scale_x;
    float fb_uv_scale_y;
    float zoom_feedback;
    float wave_feedback;
    float hue_shift_feedback;
    float glitch_feedback;
    float glow_feedback;
    float displacement_feedback;
    float perlin_feedback;
    float brightness_feedback;
    float saturation_feedback;
    float vignette_feedback;
    float chromatic_feedback;
    float film_grain_feedback;
    float pixelate_feedback;
    float edge_glow_feedback;
    float morph_feedback;
    float barrel_feedback;
    float kaleidoscope_feedback;
    float polar_feedback;
    float ripple_feedback;
    float posterize_feedback;
    float solarize_feedback;
    float channel_swap_feedback;
    float duotone_feedback;
    float emboss_feedback;
    float scanline_feedback;
    float julia_intensity;
    float julia_feedback;
    float julia_cx;
    float julia_cy;
    float burning_ship_intensity;
    float burning_ship_feedback;
    float newton_intensity;
    float newton_feedback;
    float twist_intensity;
    float twist_feedback;
    float shatter_intensity;
    float shatter_feedback;
    float mirror_intensity;
    float mirror_feedback;
    float tunnel_intensity;
    float tunnel_feedback;
    float julia_scale;
    float burning_ship_scale;
    float newton_scale;
    float crossfade;
    float image_ar_b;
    float pan_x_b;
    float pan_y_b;
    float zoom_scale_b;
    float hypno_intensity;
    float hypno_feedback;
    float hypno_overlay;
    float voronoi_intensity;
    float voronoi_feedback;
    float voronoi_density;
    float voronoi_mode;
    float voronoi_edge;
    float voronoi_motion;
    float tv_hit;
    float _pad_a;
    float invert_intensity;
    float invert_feedback;
    float greyscale_intensity;
    float greyscale_feedback;
    float greyscale_contrast;
    float tv_intensity;
    float tv_feedback;
    float tv_reactivity;
    float hypno_arms;
    float hypno_twist;
    float hypno_phase;
    float hypno_pulse;
    float _pad_b;
    float _pad_c;
    float rings_intensity;
    float rings_feedback;
    float rings_overlay;
    float rings_count;
    float rings_offset;
    float rings_drift;
    float rings_phase;
    float rings_pulse;
    float _pad_d;
    float rings_seed;
    float checker_intensity;
    float checker_feedback;
    float checker_overlay;
    float checker_segments;
    float checker_depth;
    float checker_twist;
    float checker_curve;
    float checker_fog;
    float checker_phase;
    float checker_pulse;
    float _pad_e;
    float source_dim;
    float melt_intensity;
    float melt_feedback;
    float melt_size;
    float melt_smear;
    float melt_density;
    float melt_phase;
    float y_up;
    float _melt_pad;
    float bleed_intensity;
    float bleed_feedback;
    float bleed_sens;
    float bleed_length;
    float bleed_width;
    float bleed_ink;
    float bleed_phase;
    float _bleed_pad;
    vec4 effect_order[13];
    vec4 fx_comp[52];     // per effect id: mask slot (0 none), invert, blend mode, 1 - opacity
    vec4 masks[15];       // 5 per mask, see EffectUBO
    vec4 grad_stops[8];   // r, g, b, position
    vec4 grad_cfg;        // intensity, source, stop count, phase
    vec4 grad_cfg2;       // spread, luma, react, feedback
    vec4 lut_cfg;         // intensity, size, feedback, _
    vec4 glow_cfg;        // Mask Glow intensity, mask, feedback, mask view
    vec4 layer_cfg[2];    // opacity, blend, mask (negative: inverted), over
    vec4 layer_xf[2];     // x, y, zoom, angle
    vec4 layer_ext[2];    // aspect ratio, fit, present, react
    vec4 slice_cfg;       // Strip Offset intensity, count, direction, seed
    vec4 slice_cfg2;      // react, feedback
    vec4 depth_cfg;       // Model Depth map present, frame pass (uv is the frame position)
    vec4 depth_xf;        // how the depth map is framed: aspect ratio, pan x, pan y, zoom
    vec4 depth_xf2;       // cinematic zoom, pan x, pan y of the main pass; its viewport ratio
    vec4 stage_cfg;       // pass mode: 0 effects, 1 composite a stage, 2 Depth of Field, 3 Luma Depth
    vec4 stage_comp;      // the stage's mask, invert, blend mode, 1 - opacity
    vec4 fog_cfg;         // Depth Fog intensity, density, start, end
    vec4 fog_cfg2;        // fog colour rgb, height falloff
    vec4 fog_cfg3;        // depth source (0 model, 1 luma), react, feedback, _
    vec4 par_cfg;         // Depth Parallax intensity, motion, phase, depth source
    vec4 par_cfg2;        // react, feedback, edges (0 stretch, 1 zoom in), _
    vec4 dof_cfg;         // Depth of Field focus, aperture, near/far bias, depth source
    vec4 dof_cfg2;        // react, rack focus target, its audio input, _
    // Audio inputs per effect id, then per mask and layer (EffectParams::audio; their
    // sources are picked in each effect's panel).
    vec4 fx_audio[57];
} u;

const int FX_WAVE         = 0;
const int FX_DISPLACEMENT = 1;
const int FX_PERLIN       = 2;
const int FX_BARREL       = 3;
const int FX_RIPPLE       = 4;
const int FX_POLAR        = 5;
const int FX_KALEIDOSCOPE = 6;
const int FX_PIXELATE     = 7;
const int FX_ZOOM         = 8;
const int FX_HUE_SHIFT    = 9;
const int FX_SATURATION   = 10;
const int FX_BRIGHTNESS   = 11;
const int FX_POSTERIZE    = 12;
const int FX_SOLARIZE     = 13;
const int FX_DUOTONE      = 14;
const int FX_CHANNEL_SWAP = 15;
const int FX_GLOW         = 16;
const int FX_EDGE_GLOW    = 17;
const int FX_EMBOSS       = 18;
const int FX_MORPH        = 19;
const int FX_SCANLINES    = 20;
const int FX_VIGNETTE     = 21;
const int FX_CHROMATIC    = 22;
const int FX_FILM_GRAIN   = 23;
const int FX_GLITCH       = 24;
const int FX_TRAILS       = 25;
const int FX_TWIST        = 26;
const int FX_SHATTER      = 27;
const int FX_MIRROR       = 28;
const int FX_TUNNEL       = 29;
const int FX_JULIA        = 30;
const int FX_BURNING_SHIP = 31;
const int FX_NEWTON       = 32;
const int FX_VORONOI      = 33;
const int FX_INVERT       = 34;
const int FX_GREYSCALE    = 35;
const int FX_TV           = 36;
const int FX_HYPNO        = 37;
const int FX_RINGS        = 38;
const int FX_CHECKER      = 39;
const int FX_MELT         = 40;
const int FX_BLEED        = 41;
const int FX_GRADIENT_MAP = 42;
const int FX_LUT          = 43;
const int FX_MASK_GLOW    = 44;
const int FX_SLICES       = 45;
const int FX_DEPTH_FOG    = 46;
const int FX_DEPTH_PARALLAX = 47;
const int FX_COUNT        = 48;
// Audio input `slot` of effect `fx` (see kAudioRoles).
#define FXA(fx, slot) u.fx_audio[fx][slot]

const int MASK_COUNT  = 3;
const int MASK_AUDIO  = 52;   // fx_audio rows of the masks (kAudioMask0), then the layers
const int LAYER_AUDIO = 55;
const int MASK_OFF    = 0;
const int MASK_PORTAL = 1;
const int MASK_CIRCLE = 2;
const int MASK_RING   = 3;
const int MASK_LUMA   = 4;
const int MASK_EDGES  = 5;
const int MASK_FRAME  = 6;
const int MASK_DEPTH  = 7;   // pseudo-depth from smoothed brightness
const int MASK_MODEL_DEPTH = 8;   // depth from the model, per clip

int fx_at(int i) {
    int slot = i + 1;
    return int(u.effect_order[slot / 4][slot % 4]);
}

// Neighbourhood effects (glow / edge glow / emboss / erode-dilate) sample the
// image at offset UVs. In a single pass there is no intermediate texture, so
// without help their taps would read the RAW source and discard any colour
// effect (greyscale, invert, hue, …) applied earlier in the chain. graded_tap()
// reconstructs a tap as those earlier pointwise colour effects would have left
// it, so e.g. erode/dilate correctly operates on the greyscaled/inverted output.
// `before` = the sampling effect's slot index, so only effects ordered before it
// are applied (an effect placed AFTER the neighbourhood effect is not). Defined
// below main's helpers; forward-declared here for the neighbourhood functions.
vec3 graded_tap(vec2 uv, int before);

// Frames a source into the viewport with its own pan/zoom + cover-fit aspect
// ratio, then samples it. Each source is positioned independently so a crossfade
// never changes an image's size or aspect ratio.
vec4 sample_positioned(sampler2D tex, vec2 uv, float ar, float px, float py, float z) {
    uv = (uv - 0.5) / z + 0.5;
    uv -= vec2(px, py);
    if (ar > u.viewport_ar) {
        float frac = u.viewport_ar / ar;
        uv.x = (1.0 - frac) * 0.5 + uv.x * frac;
    } else {
        float frac = ar / u.viewport_ar;
        uv.y = (1.0 - frac) * 0.5 + uv.y * frac;
    }
    return texture(tex, uv);
}

// Samples the active background source: a crossfade blend of image A (u_image)
// and image B (u_image_b), each independently framed. crossfade == 0 → A only
// (the common case), so the second sample is skipped.
// ── Overlay layers ────────────────────────────────────────────────────────────

const int LAYER_COUNT = 2;
// Each layer's weight at this fragment (opacity, fade, music and mask), set once
// in main() so the many source taps do not evaluate the mask again.
float g_layer_w[2] = float[2](0.0, 0.0);

// Samples overlay layer i at a frame position: centred at (x, y), rotated, zoomed,
// and filling the frame (or showing all of itself, for fit). Transparent outside.
vec4 sample_layer(int i, vec2 uv) {
    vec4  x  = u.layer_xf[i], e = u.layer_ext[i];
    vec4  au = u.fx_audio[LAYER_AUDIO + i];
    float z  = max(x.z, 0.01) * (1.0 + e.w * (0.12 * au.y + 0.06 * au.x));
    // In frame coordinates from the top left on every backend; the layer's
    // image is uploaded unflipped, so its first row is at t.y = 0.
    vec2  p  = vec2(uv.x, u.y_up > 0.5 ? 1.0 - uv.y : uv.y);
    vec2  q  = (p - x.xy) * vec2(u.viewport_ar, 1.0);
    float ca = cos(x.w), sa = sin(x.w);
    q = mat2(ca, -sa, sa, ca) * q / z;
    float ar = max(e.x, 1e-3);
    float h  = e.y < 0.5 ? max(1.0, u.viewport_ar / ar) : min(1.0, u.viewport_ar / ar);
    vec2  t  = q / (vec2(ar, 1.0) * h) + 0.5;
    if (any(lessThan(t, vec2(0.0))) || any(greaterThan(t, vec2(1.0)))) return vec4(0.0);
    return i == 0 ? texture(u_layer0, t) : texture(u_layer1, t);
}

vec3 blend_mode(vec3 a, vec3 b, int mode);

vec3 composite_layer(int i, vec3 base, vec2 uv, float w) {
    vec4 l = sample_layer(i, uv);
    float a = l.a * w;
    if (a <= 0.0) return base;
    return mix(base, blend_mode(base, l.rgb, int(u.layer_cfg[i].y + 0.5)), a);
}

// Composites the layers that sit below (over = 0) or over (1) the effects.
vec3 composite_layers(vec3 base, vec2 uv, float over) {
    for (int i = 0; i < LAYER_COUNT; i++)
        if (g_layer_w[i] > 0.0 && abs(u.layer_cfg[i].w - over) < 0.5)
            base = composite_layer(i, base, uv, g_layer_w[i]);
    return base;
}

vec4 src_sample(vec2 uv) {
    vec4 a = sample_positioned(u_image, uv, u.image_ar, u.pan_x, u.pan_y, u.zoom_scale);
    vec4 ab = a;
    if (u.crossfade > 0.0) {
        vec4 b = sample_positioned(u_image_b, uv, u.image_ar_b, u.pan_x_b, u.pan_y_b, u.zoom_scale_b);
        ab = mix(a, b, u.crossfade);
    }
    return vec4(composite_layers(ab.rgb * (1.0 - u.source_dim), uv, 0.0), ab.a);
}

// ── Colour helpers ────────────────────────────────────────────────────────────

vec3 rgb_to_hsv(vec3 c) {
    vec4 K = vec4(0.0, -1.0/3.0, 2.0/3.0, -1.0);
    vec4 p = mix(vec4(c.bg, K.wz), vec4(c.gb, K.xy), step(c.b, c.g));
    vec4 q = mix(vec4(p.xyw, c.r), vec4(c.r, p.yzx), step(p.x, c.r));
    float d = q.x - min(q.w, q.y);
    return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + 1e-10)),
                d / (q.x + 1e-10), q.x);
}

vec3 hsv_to_rgb(vec3 c) {
    vec4 K = vec4(1.0, 2.0/3.0, 1.0/3.0, 3.0);
    vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

// ── Noise helpers (for perlin warp) ──────────────────────────────────────────

float hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p.yx + 19.19);
    return fract(p.x * p.y);
}

float value_noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(hash21(i),                    hash21(i + vec2(1.0, 0.0)), f.x),
        mix(hash21(i + vec2(0.0, 1.0)),   hash21(i + vec2(1.0, 1.0)), f.x),
        f.y);
}

// ── Masks, blend modes, gradient map, LUT ────────────────────────────────────

float luma_of(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

// Value noise with an integer hash of the lattice point, so each corner value is
// exactly the same in the cells that share it. (The float hash can come out
// slightly differently in neighbouring cells, which tears a smooth rim into rays.)
float lattice_hash(ivec2 i) {
    uint h = uint(i.x) * 0x8da6b343u ^ uint(i.y) * 0xd8163841u;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    h ^= h >> 15;
    return float(h & 0xffffffu) / 16777215.0;
}

float mask_noise(vec2 p) {
    vec2  fl = floor(p);
    ivec2 i  = ivec2(fl);
    vec2  f  = p - fl;
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(lattice_hash(i),               lattice_hash(i + ivec2(1, 0)), f.x),
               mix(lattice_hash(i + ivec2(0, 1)), lattice_hash(i + ivec2(1, 1)), f.x), f.y);
}

float fbm2(vec2 p) {
    float a = 0.5, sum = 0.0;
    for (int i = 0; i < 4; i++) {
        sum += a * mask_noise(p);
        p = p * 2.03 + 17.1;
        a *= 0.5;
    }
    return sum;   // about 0..0.94, mean 0.47
}

// Screen position for masks: x right, y down from the top of the frame.
vec2 mask_pos() {
    return vec2(frag_uv.x, u.y_up > 0.5 ? 1.0 - frag_uv.y : frag_uv.y);
}

int mask_shape(int m) { return int(u.masks[m * 5].x + 0.5); }

bool mask_is_field(int shape) {
    return shape == MASK_LUMA || shape == MASK_EDGES || shape == MASK_DEPTH ||
           shape == MASK_MODEL_DEPTH;
}

// Signed distance (negative inside, in frame heights) to the edge of an analytic
// mask shape. Its Swell and Pulse inputs swell and pulse it, by the mask's React.
float mask_sd(int m, vec2 p) {
    vec4  a = u.masks[m * 5], b = u.masks[m * 5 + 1], c = u.masks[m * 5 + 2];
    int   shape = int(a.x + 0.5);
    float react = c.y;
    vec4  au    = u.fx_audio[MASK_AUDIO + m];
    float swell = 1.0 + react * (0.35 * au.x + 0.25 * au.y);
    vec2  q = (p - a.yz) * vec2(u.viewport_ar, 1.0);
    float r = a.w * swell;
    if (shape == MASK_PORTAL) {
        // The rim is pushed in and out by noise flowing around it, and the whole
        // shape is warped by a second, finer noise: an organic, breathing portal.
        float ang = atan(q.y, q.x);
        vec2  dir = vec2(cos(ang), sin(ang));
        float sc  = 1.0 + 6.0 * b.w;
        float amt = b.z * (1.0 + react * au.z);
        float n1  = fbm2(dir * sc + vec2(c.x, -0.7 * c.x)) - 0.47;
        float n2  = mask_noise(q * sc * 0.8 / max(r, 0.05) + vec2(-0.6 * c.x, c.x)) - 0.5;
        // Fade the deformation out towards the centre, where the angular noise would
        // otherwise converge into rays.
        float l = length(q);
        return l - r * (1.0 + smoothstep(0.0, 0.8 * r, l) * (1.2 * amt * n1 + 0.35 * amt * n2));
    }
    if (shape == MASK_CIRCLE) return length(q) - r;
    if (shape == MASK_RING)   return abs(length(q) - r) - 0.5 * b.x * swell;
    if (shape == MASK_FRAME) {
        vec2 e = min(p, 1.0 - p) * vec2(u.viewport_ar, 1.0);
        return min(e.x, e.y) - b.x * swell;   // inside = the border
    }
    return 1e3;
}

float edge_strength(vec2 uv) {
    vec2 px = vec2(1.0 / u.viewport_ar, 1.0) * 0.0018;
    float tl = luma_of(src_sample(uv + px * vec2(-1.0, -1.0)).rgb);
    float tc = luma_of(src_sample(uv + px * vec2( 0.0, -1.0)).rgb);
    float tr = luma_of(src_sample(uv + px * vec2( 1.0, -1.0)).rgb);
    float ml = luma_of(src_sample(uv + px * vec2(-1.0,  0.0)).rgb);
    float mr = luma_of(src_sample(uv + px * vec2( 1.0,  0.0)).rgb);
    float bl = luma_of(src_sample(uv + px * vec2(-1.0,  1.0)).rgb);
    float bc = luma_of(src_sample(uv + px * vec2( 0.0,  1.0)).rgb);
    float br = luma_of(src_sample(uv + px * vec2( 1.0,  1.0)).rgb);
    float gx = (tr + 2.0 * mr + br) - (tl + 2.0 * ml + bl);
    float gy = (bl + 2.0 * bc + br) - (tl + 2.0 * tc + tr);
    return clamp(length(vec2(gx, gy)) * 1.5, 0.0, 1.0);
}

// Coverage 0..1 of mask m at screen position p. `col` is the picture there (for
// the luminance key; x < 0 = sample the source at uv). `extra` widens the edge.
// Pseudo-depth: brightness smoothed over a wide area (so texture and small
// highlights drop out and only the large-scale haze remains), mapped from Luma
// Low (near, 0) to Luma High (far, 1). In fog, mist and aerial perspective the
// distance is brighter; Invert flips it for dark distances (night, tunnels).
float luma_depth(int m, vec2 uv, float extra) {
    vec4  b = u.masks[m * 5 + 1], c = u.masks[m * 5 + 2];
    float r = 0.02 + 0.5 * max(b.y, 0.0) + extra;
    vec2  a = vec2(r / u.viewport_ar, r);
    float sum = luma_of(src_sample(uv).rgb), wsum = 1.0;
    for (int i = 0; i < 20; ++i) {
        float ang = float(i) * 2.39996;               // golden angle spiral
        float rad = sqrt((float(i) + 0.5) / 20.0);
        float w   = 1.0 - 0.5 * rad;
        sum  += w * luma_of(src_sample(uv + a * rad * vec2(cos(ang), sin(ang))).rgb);
        wsum += w;
    }
    float l  = sum / wsum;
    float lo = c.z - 0.12 * c.y * u.fx_audio[MASK_AUDIO + m].y, hi = max(c.w, lo + 1e-3);
    return smoothstep(lo, hi, l);
}

// The Model Depth map at uv (0 near, 1 far), framed like the picture. In the main
// pass uv is after the cinematic move; in a frame pass (a stage, or the effects
// after one) it is the frame position, so the main pass's move is applied first.
#include "depth_frame.glsl"
float depth_map(vec2 uv) {
    return texture(u_depth, depth_frame_uv(uv, u.depth_xf, u.depth_xf2, u.depth_cfg.y > 0.5)).r;
}

// Brightness smoothed over a wide area, as a stand-in for depth (bright far).
float luma_depth_at(vec2 uv) {
    vec2  a = vec2(0.06 / u.viewport_ar, 0.06);
    float sum = luma_of(src_sample(uv).rgb), wsum = 1.0;
    for (int i = 0; i < 12; ++i) {
        float ang = float(i) * 2.39996;
        float rad = sqrt((float(i) + 0.5) / 12.0);
        sum  += luma_of(src_sample(uv + a * rad * vec2(cos(ang), sin(ang))).rgb);
        wsum += 1.0;
    }
    return sum / wsum;
}

// The depth an effect uses (0 near, 1 far): the model's (source 0) or the luma
// stand-in (1). False when the model's is asked for and there is none.
bool have_depth(float source) { return source > 0.5 || u.depth_cfg.x > 0.5; }
float effect_depth(float source, vec2 uv) {
    return source > 0.5 ? luma_depth_at(uv) : depth_map(uv);
}

// Depth from the model (0 near, 1 far), framed like the picture, mapped from
// Luma Low (near) to Luma High (far). Without a depth map, everything is near.
float model_depth(int m, vec2 uv, float extra) {
    if (u.depth_cfg.x < 0.5) return 0.0;
    vec4  b = u.masks[m * 5 + 1], c = u.masks[m * 5 + 2];
    float d = depth_map(uv);
    float soft = max(b.y, 1e-3) + extra;
    float lo = c.z - 0.12 * c.y * u.fx_audio[MASK_AUDIO + m].y, hi = max(c.w, lo + 1e-3);
    return smoothstep(lo - soft, hi + soft, d);
}

float mask_cover(int m, vec2 p, vec3 col, vec2 uv, float extra) {
    vec4  b = u.masks[m * 5 + 1], c = u.masks[m * 5 + 2];
    int   shape = mask_shape(m);
    float soft  = max(b.y, 1e-3) + extra;
    if (shape == MASK_OFF) return 1.0;
    if (shape == MASK_LUMA) {
        if (col.x < 0.0) col = src_sample(uv).rgb;
        float l  = luma_of(col);
        float lo = c.z - 0.15 * c.y * u.fx_audio[MASK_AUDIO + m].y, hi = c.w;   // Pulse opens the key
        float k  = smoothstep(lo - soft, lo + soft, l);
        if (hi < 0.999) k *= 1.0 - smoothstep(hi - soft, hi + soft, l);
        return k;
    }
    if (shape == MASK_DEPTH) return luma_depth(m, uv, extra);
    if (shape == MASK_MODEL_DEPTH) return model_depth(m, uv, extra);
    if (shape == MASK_EDGES) {
        float e = edge_strength(uv);
        return smoothstep(b.x - soft, b.x + soft, e);
    }
    return 1.0 - smoothstep(-soft, soft, mask_sd(m, p));
}

// Signed distance to mask m's edge; for the luminance key and image edges, which
// have no geometry, an estimate from the coverage.
float mask_dist(int m, vec2 p, vec3 col, vec2 uv) {
    int shape = mask_shape(m);
    if (!mask_is_field(shape)) return mask_sd(m, p);
    return (0.5 - mask_cover(m, p, col, uv, 0.0)) * 0.2;
}

vec3 blend_mode(vec3 a, vec3 b, int mode) {
    if (mode == 1) return 1.0 - (1.0 - a) * (1.0 - b);                      // screen
    if (mode == 2) return min(a + b, vec3(1.0));                             // add
    if (mode == 3) return a * b;                                             // multiply
    if (mode == 4) return abs(a - b);                                        // difference
    if (mode == 5) return mix(2.0 * a * b, 1.0 - 2.0 * (1.0 - a) * (1.0 - b),
                              step(0.5, a));                                 // overlay
    if (mode == 6) {                                                         // soft light
        vec3 d = mix(((16.0 * a - 12.0) * a + 4.0) * a, sqrt(max(a, 0.0)), step(0.25, a));
        return mix(a - (1.0 - 2.0 * b) * a * (1.0 - a), a + (2.0 * b - 1.0) * (d - a), step(0.5, b));
    }
    return b;
}

bool fx_has_comp(int fx) {
    vec4 c = u.fx_comp[fx];
    return c.x > 0.5 || c.z > 0.5 || c.w > 0.0;
}

// How much of an effect with compositing c (mask, invert, blend, 1 - opacity) is
// applied here: its opacity, times its mask's coverage.
float comp_weight(vec4 c, vec2 p, vec3 col, vec2 uv) {
    float w = 1.0 - c.w;
    int   m = int(c.x + 0.5);
    if (m >= 1 && m <= MASK_COUNT && mask_shape(m - 1) != MASK_OFF) {
        float cov = mask_cover(m - 1, p, col, uv, 0.0);
        w *= c.y > 0.5 ? 1.0 - cov : cov;
    }
    return w;
}

float fx_weight(int fx, vec2 p, vec3 col, vec2 uv) { return comp_weight(u.fx_comp[fx], p, col, uv); }

vec3 comp_apply(vec4 c, vec3 pre, vec3 post, vec2 p, vec2 uv) {
    vec3 b = blend_mode(pre, post, int(c.z + 0.5));
    return mix(pre, b, comp_weight(c, p, pre, uv));
}

vec3 fx_composite(int fx, vec3 pre, vec3 post, vec2 p, vec2 uv) {
    return comp_apply(u.fx_comp[fx], pre, post, p, uv);
}

vec3 grad_lookup(float t) {
    int  n = int(u.grad_cfg.z + 0.5);
    vec3 c = u.grad_stops[0].rgb;
    for (int i = 1; i < 8; i++) {
        if (i >= n) break;
        vec4 s0 = u.grad_stops[i - 1], s1 = u.grad_stops[i];
        if (t >= s0.w) c = mix(s0.rgb, s1.rgb, clamp((t - s0.w) / max(s1.w - s0.w, 1e-4), 0.0, 1.0));
    }
    return c;
}

// Gradient map: luminance, or the distance from a mask's edge (hot at the edge),
// looked up in the gradient. Its Pulse input pushes the gradient along; Heat heats it.
vec3 apply_gradient_map(vec3 color, vec2 p, vec2 uv) {
    float l     = luma_of(color);
    float t     = l;
    int   src   = int(u.grad_cfg.y + 0.5);
    float react = u.grad_cfg2.z;
    if (src >= 1 && src <= MASK_COUNT && mask_shape(src - 1) != MASK_OFF) {
        float spread = max(u.grad_cfg2.x * (1.0 + 0.6 * react * FXA(FX_GRADIENT_MAP, 0)), 1e-3);
        float e = (mask_shape(src - 1) == MASK_DEPTH || mask_shape(src - 1) == MASK_MODEL_DEPTH)
                ? pow(mask_cover(src - 1, p, color, uv, 0.0), 1.0 / spread)   // colour by depth
                : clamp(1.0 - abs(mask_dist(src - 1, p, color, uv)) / spread, 0.0, 1.0);
        t = mix(e, e * (0.35 + 1.3 * l), u.grad_cfg2.y);
    }
    t = t * (1.0 + 0.3 * react * FXA(FX_GRADIENT_MAP, 0)) + u.grad_cfg.w
      + 0.12 * react * FXA(FX_GRADIENT_MAP, 1);
    t = 1.0 - abs(1.0 - mod(t, 2.0));   // scrolls back and forth, never wraps abruptly
    return mix(color, grad_lookup(t), u.grad_cfg.x);
}

vec3 apply_lut(vec3 c) {
    float n = u.lut_cfg.y;
    vec3  x = clamp(c, 0.0, 1.0) * (n - 1.0);
    float z0 = floor(x.z), z1 = min(z0 + 1.0, n - 1.0);
    float y  = (x.y + 0.5) / n;
    vec3  a  = texture(u_lut, vec2((z0 * n + x.x + 0.5) / (n * n), y)).rgb;
    vec3  b  = texture(u_lut, vec2((z1 * n + x.x + 0.5) / (n * n), y)).rgb;
    return mix(c, mix(a, b, x.z - z0), u.lut_cfg.x);
}

// Mask Glow: an additive halo around a mask's edge with a chromatic, iridescent
// fringe: each colour channel sees the edge slightly shifted, and the hue drifts
// around the rim. Its Pulse flares it.
vec3 apply_mask_glow(vec3 color, vec2 p, vec2 uv) {
    int m = int(u.glow_cfg.y + 0.5) - 1;
    if (m < 0 || m >= MASK_COUNT || mask_shape(m) == MASK_OFF) return color;
    vec4  a = u.masks[m * 5], d = u.masks[m * 5 + 3], e = u.masks[m * 5 + 4];
    float react = u.masks[m * 5 + 2].y;
    float amt   = 0.7 * u.glow_cfg.x * d.x
                * (1.0 + react * (0.9 * FXA(FX_MASK_GLOW, 0) + 0.5 * FXA(FX_MASK_GLOW, 1)));
    float reach = max(d.y * 0.2, 1e-3) * (1.0 + 0.5 * react * FXA(FX_MASK_GLOW, 1));
    float fr    = d.z;
    vec3  base  = hsv_to_rgb(vec3(e.x, e.y, 1.0));
    vec3  glow;
    if (mask_is_field(mask_shape(m))) {
        float inner = mask_cover(m, p, color, uv, 0.0);
        float outer = mask_cover(m, p, color, uv, reach);
        float g = clamp(outer - 0.6 * inner, 0.0, 1.0);
        glow = base * g * g;
    } else {
        // A broad halo outside the edge, plus a thin rim where each colour channel
        // sees the edge slightly shifted (a chromatic fringe) and the hue drifts
        // around the rim (iridescence).
        float sd   = mask_sd(m, p);
        float halo = exp(-max(sd, 0.0) / reach) * exp(min(sd, 0.0) / (0.3 * reach));
        vec3  s    = vec3(sd) - vec3(-1.0, 0.0, 1.0) * 0.12 * reach;
        vec3  rim  = exp(-abs(s) / (0.12 * reach));
        vec2  q    = (p - a.yz) * vec2(u.viewport_ar, 1.0);
        float ang  = atan(q.y, q.x) / 6.2831853;
        vec3  iri  = hsv_to_rgb(vec3(fract(e.x + 2.0 * ang + 0.05 * u.time), 0.7, 1.0));
        glow = base * halo * (1.0 - 0.5 * fr) + fr * rim * mix(vec3(1.0), iri, 0.6);
    }
    // Screen rather than add, so a bright picture does not clip to flat white.
    return 1.0 - (1.0 - color) * (1.0 - clamp(amt * glow, 0.0, 1.0));
}

// ── UV effects ────────────────────────────────────────────────────────────────

vec2 pixelate_uv(vec2 uv) {
    float drive = u.pixelate_intensity * (0.5 + FXA(FX_PIXELATE, 0) * 0.5);
    float cells = mix(300.0, 15.0, drive);
    return (floor(uv * cells) + 0.5) / cells;
}

vec2 zoom_pulse(vec2 uv) {
    vec2  c = uv - 0.5;
    float z = 1.0 + FXA(FX_ZOOM, 0) * u.zoom_intensity * 0.25
                  + FXA(FX_ZOOM, 1) * u.zoom_intensity * 0.06;
    return c / z + 0.5;
}

vec2 wave_warp(vec2 uv) {
    // base_amp keeps the effect visible at any audio level so the slider is
    // clearly audible; audio multiplies on top for reactivity.
    float amp = u.wave_intensity * (0.025 + FXA(FX_WAVE, 0) * 0.07);
    uv.x += sin(uv.y * 8.0 * u.warp_scale + u.time * 2.0)  * amp;
    uv.y += sin(uv.x * 8.0 * u.warp_scale + u.time * 1.3)  * amp * (0.5 + FXA(FX_WAVE, 1) * 0.5);
    return uv;
}

vec2 displacement_warp(vec2 uv) {
    float amp = u.displacement_intensity * (0.3 + FXA(FX_DISPLACEMENT, 0) * 0.7);
    float dx = sin(uv.y * 12.0 * u.warp_scale + u.time * 1.5) * amp * 0.04;
    float dy = cos(uv.x * 12.0 * u.warp_scale + u.time * 0.9) * amp * 0.04;
    return uv + vec2(dx, dy);
}

vec2 perlin_warp(vec2 uv) {
    float amp = u.perlin_intensity * (0.3 + FXA(FX_PERLIN, 0) * 0.7);
    vec2  t   = vec2(u.time * 0.15);
    float nx  = value_noise(uv * 3.0 * u.warp_scale + t)                    * 2.0 - 1.0;
    float ny  = value_noise(uv * 3.0 * u.warp_scale + t + vec2(5.2, 1.3))   * 2.0 - 1.0;
    return uv + vec2(nx, ny) * amp * 0.06;
}

vec2 barrel_warp(vec2 uv) {
    vec2  c  = uv - 0.5;
    float r2 = dot(c, c);
    float k  = u.barrel_intensity * (0.3 + FXA(FX_BARREL, 0) * 0.7) * 3.0;
    return uv + c * r2 * k;
}

vec2 ripple_warp(vec2 uv) {
    vec2  d    = uv - 0.5;
    float dist = length(d);
    float amp  = u.ripple_intensity * (0.3 + FXA(FX_RIPPLE, 0) * 0.7) * 0.03;
    if (dist > 0.001)
        uv += normalize(d) * sin(dist * 20.0 - u.time * 3.0) * amp;
    return uv;
}

vec2 polar_warp(vec2 uv) {
    vec2  c   = uv - 0.5;
    float r   = length(c);
    float a   = atan(c.y, c.x);
    float amp = u.polar_intensity * (0.3 + FXA(FX_POLAR, 0) * 0.7) * 0.2;
    r += amp * sin(a * 3.0 + u.time * 1.5);
    return vec2(cos(a), sin(a)) * r + 0.5;
}

vec2 kaleidoscope_uv(vec2 uv) {
    const float tau = 6.28318;
    vec2  c   = uv * 2.0 - 1.0;
    float r   = length(c);
    float a   = atan(c.y, c.x) + u.time * u.kaleidoscope_intensity * 0.3;
    float seg = tau / 6.0;
    a = mod(a, seg);
    a = abs(a - seg * 0.5);
    c = vec2(cos(a), sin(a)) * r;
    return fract(c * 0.5 + 0.5);
}

// Chromatic aberration: red and blue moved apart from the centre of the frame.
void chroma_offsets(vec2 uv, out vec2 dr, out vec2 dg, out vec2 db) {
    float amount = u.chromatic_intensity * (0.3 + FXA(FX_CHROMATIC, 0) * 0.5 + FXA(FX_CHROMATIC, 1) * 0.2);
    vec2  dir    = (uv - 0.5) * amount * 0.03;
    dr = dir;
    dg = vec2(0.0);
    db = -dir;
}

// The picture with its red, green and blue taken from uv + dr, dg and db (alpha with
// green), each blended with the feedback frame there by `fb`.
vec4 split_feedback(vec4 c, vec2 uv_fb, vec2 dr, vec2 dg, vec2 db, float fb) {
    if (fb <= 0.0) return c;
    vec4 f = vec4(texture(u_feedback, clamp(uv_fb + dr, 0.0, 1.0)).r,
                  texture(u_feedback, clamp(uv_fb + dg, 0.0, 1.0)).g,
                  texture(u_feedback, clamp(uv_fb + db, 0.0, 1.0)).b,
                  texture(u_feedback, clamp(uv_fb + dg, 0.0, 1.0)).a);
    return mix(c, f, fb);
}

vec4 sample_split(vec2 uv, vec2 uv_fb, vec2 dr, vec2 dg, vec2 db, float fb) {
    vec4 c = vec4(src_sample(clamp(uv + dr, 0.0, 1.0)).r,
                  src_sample(clamp(uv + dg, 0.0, 1.0)).g,
                  src_sample(clamp(uv + db, 0.0, 1.0)).b,
                  src_sample(clamp(uv + dg, 0.0, 1.0)).a);
    return split_feedback(c, uv_fb, dr, dg, db, fb);
}

vec4 apply_chromatic(vec2 uv, vec2 uv_fb) {
    vec2 dr, dg, db;
    chroma_offsets(uv, dr, dg, db);
    return sample_split(uv, uv_fb, dr, dg, db, u.chromatic_feedback);
}

// ── Colour effects ────────────────────────────────────────────────────────────

vec3 apply_saturation(vec3 color) {
    float boost = u.saturation_intensity * (0.5 + FXA(FX_SATURATION, 0) * 0.5);
    vec3  hsv   = rgb_to_hsv(color);
    hsv.y = clamp(hsv.y * (1.0 + boost * 2.0), 0.0, 1.0);
    return hsv_to_rgb(hsv);
}

vec3 apply_brightness(vec3 color) {
    float boost = u.brightness_intensity * (0.4 + FXA(FX_BRIGHTNESS, 0) * 0.4 + FXA(FX_BRIGHTNESS, 1) * 0.2);
    return clamp(color * (1.0 + boost), 0.0, 1.0);
}

vec3 apply_vignette(vec3 color, vec2 uv) {
    float dist     = length(uv - 0.5) * 1.8;
    float strength = u.vignette_intensity * (0.5 + FXA(FX_VIGNETTE, 0) * 0.5);
    float v        = 1.0 - smoothstep(0.3, 1.2, dist * strength);
    return color * v;
}

vec3 apply_film_grain(vec3 color, vec2 uv) {
    float strength = u.film_grain_intensity * (0.3 + FXA(FX_FILM_GRAIN, 0) * 0.7);
    float t        = floor(u.time * 60.0);
    float grain    = fract(sin(dot(uv + t * 0.001, vec2(127.1, 311.7))) * 43758.5453);
    grain = (grain * 2.0 - 1.0) * strength * 0.12;
    return clamp(color + grain, 0.0, 1.0);
}

vec3 apply_posterize(vec3 color) {
    float levels = ceil(mix(8.0, 2.0, u.posterize_intensity * (0.4 + FXA(FX_POSTERIZE, 0) * 0.6)));
    return floor(color * levels) / max(levels - 1.0, 1.0);
}

vec3 apply_solarize(vec3 color) {
    float thresh = 1.0 - u.solarize_intensity * (0.4 + FXA(FX_SOLARIZE, 0) * 0.6);
    float luma   = dot(color, vec3(0.299, 0.587, 0.114));
    return mix(color, 1.0 - color, step(thresh, luma));
}

vec3 apply_invert(vec3 color) {
    return mix(color, 1.0 - color, u.invert_intensity);
}

vec3 apply_greyscale(vec3 color) {
    float luma = dot(color, vec3(0.299, 0.587, 0.114));
    // Contrast pivots around mid-grey: 0 = flat, 1 = neutral, 2 = punchy.
    luma = clamp((luma - 0.5) * u.greyscale_contrast + 0.5, 0.0, 1.0);
    return mix(color, vec3(luma), u.greyscale_intensity);
}

vec3 apply_duotone(vec3 color) {
    float luma  = dot(color, vec3(0.299, 0.587, 0.114));
    float hue_a = mod(FXA(FX_DUOTONE, 0) * 0.5 + u.time * 0.02 * u.duotone_intensity, 1.0);
    float hue_b = mod(hue_a + 0.5, 1.0);
    vec3 dark   = hsv_to_rgb(vec3(hue_a, 0.9, 0.15));
    vec3 light  = hsv_to_rgb(vec3(hue_b, 0.6, 1.0));
    return mix(color, mix(dark, light, luma), u.duotone_intensity);
}

vec3 apply_channel_swap(vec3 color) {
    float t = u.channel_swap_intensity * clamp(FXA(FX_CHANNEL_SWAP, 0) * 0.6 + FXA(FX_CHANNEL_SWAP, 1) * 0.3
                                         + FXA(FX_CHANNEL_SWAP, 2) * 0.1, 0.0, 1.0);
    return mix(color, color.brg, t);
}

// Emboss: blends neighbor samples between u_image and u_feedback.
vec3 apply_emboss(vec3 color, vec2 uv, vec2 uv_fb, int idx) {
    float strength = u.emboss_intensity * (0.4 + FXA(FX_EMBOSS, 0) * 0.6);
    float angle    = u.time * 0.3;
    vec2  dir      = vec2(cos(angle), sin(angle)) * 0.003;
    float fb       = u.emboss_feedback;
    vec3  hi, lo;
    if (fb > 0.0) {
        hi = mix(graded_tap(clamp(uv    + dir, 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb + dir, 0.0, 1.0)).rgb, fb);
        lo = mix(graded_tap(clamp(uv    - dir, 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb - dir, 0.0, 1.0)).rgb, fb);
    } else {
        hi = graded_tap(clamp(uv + dir, 0.0, 1.0), idx);
        lo = graded_tap(clamp(uv - dir, 0.0, 1.0), idx);
    }
    vec3 emboss = (hi - lo) * 0.5 + 0.5;
    return mix(color, emboss, strength);
}

vec3 apply_scanlines(vec3 color, vec2 uv) {
    float density = (100.0 + u.scanline_intensity * 150.0) * 3.14159;
    float line    = pow(sin(uv.y * density), 2.0);
    float depth   = u.scanline_intensity * (0.3 + FXA(FX_SCANLINES, 0) * 0.5);
    return color * (1.0 - depth * (1.0 - line));
}

// Morph (dilate/erode): blends neighbor samples between u_image and u_feedback.
vec3 apply_morph(vec3 color, vec2 uv, vec2 uv_fb, int idx) {
    // loud → dilate (max of neighbourhood, bright areas grow)
    // quiet → erode  (min of neighbourhood, bright areas shrink)
    float drive = FXA(FX_MORPH, 0) * 0.6 + FXA(FX_MORPH, 1) * 0.4;
    float r = u.morph_intensity * 0.015;
    float d = r * 0.707;
    float fb = u.morph_feedback;

    vec3 hi = color, lo = color, s;
    if (fb > 0.0) {
        s = mix(graded_tap(clamp(uv + vec2( r,  0.0), 0.0, 1.0), idx), texture(u_feedback, clamp(uv_fb + vec2( r,  0.0), 0.0, 1.0)).rgb, fb); hi = max(hi, s); lo = min(lo, s);
        s = mix(graded_tap(clamp(uv + vec2(-r,  0.0), 0.0, 1.0), idx), texture(u_feedback, clamp(uv_fb + vec2(-r,  0.0), 0.0, 1.0)).rgb, fb); hi = max(hi, s); lo = min(lo, s);
        s = mix(graded_tap(clamp(uv + vec2( 0.0,  r), 0.0, 1.0), idx), texture(u_feedback, clamp(uv_fb + vec2( 0.0,  r), 0.0, 1.0)).rgb, fb); hi = max(hi, s); lo = min(lo, s);
        s = mix(graded_tap(clamp(uv + vec2( 0.0, -r), 0.0, 1.0), idx), texture(u_feedback, clamp(uv_fb + vec2( 0.0, -r), 0.0, 1.0)).rgb, fb); hi = max(hi, s); lo = min(lo, s);
        s = mix(graded_tap(clamp(uv + vec2( d,   d),  0.0, 1.0), idx), texture(u_feedback, clamp(uv_fb + vec2( d,   d),  0.0, 1.0)).rgb, fb); hi = max(hi, s); lo = min(lo, s);
        s = mix(graded_tap(clamp(uv + vec2(-d,   d),  0.0, 1.0), idx), texture(u_feedback, clamp(uv_fb + vec2(-d,   d),  0.0, 1.0)).rgb, fb); hi = max(hi, s); lo = min(lo, s);
        s = mix(graded_tap(clamp(uv + vec2( d,  -d),  0.0, 1.0), idx), texture(u_feedback, clamp(uv_fb + vec2( d,  -d),  0.0, 1.0)).rgb, fb); hi = max(hi, s); lo = min(lo, s);
        s = mix(graded_tap(clamp(uv + vec2(-d,  -d),  0.0, 1.0), idx), texture(u_feedback, clamp(uv_fb + vec2(-d,  -d),  0.0, 1.0)).rgb, fb); hi = max(hi, s); lo = min(lo, s);
    } else {
        s = graded_tap(clamp(uv + vec2( r,  0.0), 0.0, 1.0), idx); hi = max(hi, s); lo = min(lo, s);
        s = graded_tap(clamp(uv + vec2(-r,  0.0), 0.0, 1.0), idx); hi = max(hi, s); lo = min(lo, s);
        s = graded_tap(clamp(uv + vec2( 0.0,  r), 0.0, 1.0), idx); hi = max(hi, s); lo = min(lo, s);
        s = graded_tap(clamp(uv + vec2( 0.0, -r), 0.0, 1.0), idx); hi = max(hi, s); lo = min(lo, s);
        s = graded_tap(clamp(uv + vec2( d,   d),  0.0, 1.0), idx); hi = max(hi, s); lo = min(lo, s);
        s = graded_tap(clamp(uv + vec2(-d,   d),  0.0, 1.0), idx); hi = max(hi, s); lo = min(lo, s);
        s = graded_tap(clamp(uv + vec2( d,  -d),  0.0, 1.0), idx); hi = max(hi, s); lo = min(lo, s);
        s = graded_tap(clamp(uv + vec2(-d,  -d),  0.0, 1.0), idx); hi = max(hi, s); lo = min(lo, s);
    }

    float t = clamp((drive - 0.5) * 2.0, -1.0, 1.0);
    return t >= 0.0 ? mix(color, hi, t) : mix(color, lo, -t);
}

// Edge glow: blends corner samples between u_image and u_feedback.
vec3 apply_edge_glow(vec3 color, vec2 uv, vec2 uv_fb, int idx) {
    // The music drives the kernel radius so edges physically expand on hits.
    float drive    = FXA(FX_EDGE_GLOW, 0) * 0.6 + FXA(FX_EDGE_GLOW, 1) * 0.3 + FXA(FX_EDGE_GLOW, 2) * 0.1;
    float r        = 0.002 + drive * u.edge_glow_intensity * 0.025;
    float strength = u.edge_glow_intensity * drive;
    float fb       = u.edge_glow_feedback;
    vec3 tl, tr, bl, br;
    if (fb > 0.0) {
        tl = mix(graded_tap(clamp(uv    + vec2(-r, -r), 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb + vec2(-r, -r), 0.0, 1.0)).rgb, fb);
        tr = mix(graded_tap(clamp(uv    + vec2( r, -r), 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb + vec2( r, -r), 0.0, 1.0)).rgb, fb);
        bl = mix(graded_tap(clamp(uv    + vec2(-r,  r), 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb + vec2(-r,  r), 0.0, 1.0)).rgb, fb);
        br = mix(graded_tap(clamp(uv    + vec2( r,  r), 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb + vec2( r,  r), 0.0, 1.0)).rgb, fb);
    } else {
        tl = graded_tap(clamp(uv + vec2(-r, -r), 0.0, 1.0), idx);
        tr = graded_tap(clamp(uv + vec2( r, -r), 0.0, 1.0), idx);
        bl = graded_tap(clamp(uv + vec2(-r,  r), 0.0, 1.0), idx);
        br = graded_tap(clamp(uv + vec2( r,  r), 0.0, 1.0), idx);
    }
    vec3 gx   = (tr + br) - (tl + bl);
    vec3 gy   = (bl + br) - (tl + tr);
    vec3 edge = sqrt(gx * gx + gy * gy);
    return min(color + edge * strength * 6.0, vec3(1.0));
}

vec3 hue_shift(vec3 rgb) {
    vec3 hsv  = rgb_to_hsv(rgb);
    hsv.x     = fract(hsv.x + FXA(FX_HUE_SHIFT, 0) * u.hue_shift_intensity * 0.5);
    return hsv_to_rgb(hsv);
}

// Glow: blends neighbor samples between u_image and u_feedback.
vec3 apply_glow(vec3 color, vec2 uv, vec2 uv_fb, int idx) {
    float strength = u.glow_intensity * (0.4 + FXA(FX_GLOW, 0) * 0.6);
    float r        = 0.008 * strength;
    float fb       = u.glow_feedback;
    vec3  s        = vec3(0.0);
    if (fb > 0.0) {
        s += mix(graded_tap(clamp(uv    + vec2( r,  0.0), 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb + vec2( r,  0.0), 0.0, 1.0)).rgb, fb);
        s += mix(graded_tap(clamp(uv    + vec2(-r,  0.0), 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb + vec2(-r,  0.0), 0.0, 1.0)).rgb, fb);
        s += mix(graded_tap(clamp(uv    + vec2( 0.0,  r), 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb + vec2( 0.0,  r), 0.0, 1.0)).rgb, fb);
        s += mix(graded_tap(clamp(uv    + vec2( 0.0, -r), 0.0, 1.0), idx),
                 texture(u_feedback, clamp(uv_fb + vec2( 0.0, -r), 0.0, 1.0)).rgb, fb);
    } else {
        s += graded_tap(clamp(uv + vec2( r,  0.0), 0.0, 1.0), idx);
        s += graded_tap(clamp(uv + vec2(-r,  0.0), 0.0, 1.0), idx);
        s += graded_tap(clamp(uv + vec2( 0.0,  r), 0.0, 1.0), idx);
        s += graded_tap(clamp(uv + vec2( 0.0, -r), 0.0, 1.0), idx);
    }
    vec3 bloom = max(s / 4.0 - 0.4, vec3(0.0));
    return min(color + bloom * strength * 4.0, vec3(1.0));
}

// Glitch: rows of the picture shifted sideways, its channels split apart.
void glitch_offsets(vec2 uv, out vec2 dr, out vec2 dg, out vec2 db) {
    float intensity = u.glitch_intensity * (0.3 + FXA(FX_GLITCH, 0) * 0.4 + FXA(FX_GLITCH, 1) * 0.3);

    float t        = floor(u.time * 12.0) / 12.0;
    float row      = floor(uv.y * 24.0);
    float rand_row = fract(sin(row * 38.5 + t * 73.1) * 4375.85);
    float shift    = (rand_row > (1.0 - intensity * 0.4))
                     ? (rand_row - 0.5) * intensity * 0.15
                     : 0.0;
    float split = intensity * 0.012;
    dr = vec2(shift + split, 0.0);
    dg = vec2(shift,         0.0);
    db = vec2(shift - split, 0.0);
}

vec4 apply_glitch(vec2 uv, vec2 uv_fb) {
    vec2 dr, dg, db;
    glitch_offsets(uv, dr, dg, db);
    return sample_split(uv, uv_fb, dr, dg, db, u.glitch_feedback);
}

// ── Music-driven UV warps ─────────────────────────────────────────────────────

vec2 twist_warp(vec2 uv) {
    vec2  c     = uv - 0.5;
    float r     = length(c);
    float a     = atan(c.y, c.x);
    // Rotation per unit of radius; peaks sharply on pulse.
    float twist = u.twist_intensity * (0.5 + FXA(FX_TWIST, 0) * 0.5 + FXA(FX_TWIST, 1) * 0.4) * 3.14159;
    float warped_a = a + twist * r;
    return clamp(vec2(cos(warped_a), sin(warped_a)) * r + 0.5, 0.0, 1.0);
}

vec2 shatter_warp(vec2 uv) {
    // Divide screen into a grid; each cell drifts in a random direction,
    // with amplitude spiking on pulses and change hits.
    float grid    = 4.0 + u.shatter_intensity * 12.0;
    vec2  cell_id = floor(uv * grid);
    float h       = hash21(cell_id);
    float amp     = u.shatter_intensity * (FXA(FX_SHATTER, 0) * 0.06 + FXA(FX_SHATTER, 1) * 0.10
                                         + FXA(FX_SHATTER, 2) * 0.05);
    vec2  disp    = vec2(cos(h * 6.28318 + u.time * 0.4),
                         sin(h * 6.28318 + u.time * 0.4)) * amp;
    return clamp(uv + disp, 0.0, 1.0);
}

vec2 slice_warp(vec2 uv) {
    // Cuts the frame into strips; on each pulse some of them jump sideways (wrapping
    // round), by more with louder swell.
    float n     = 4.0 + floor(u.slice_cfg.y * 60.0);
    bool  vert  = u.slice_cfg.z > 0.5;
    float id    = floor((vert ? uv.x : uv.y) * n);
    float seed  = u.slice_cfg.w;
    float h     = hash21(vec2(id, seed * 1.37 + 3.1)) - 0.5;
    float moves = step(0.45, hash21(vec2(id + 17.0, seed * 0.71 + 9.2)));
    float drive = u.slice_cfg.x * (0.25 + u.slice_cfg2.x * (1.2 * FXA(FX_SLICES, 0) + 0.6 * FXA(FX_SLICES, 1)));
    float off   = h * 0.35 * drive * moves;
    if (vert) uv.y = fract(uv.y + off);
    else      uv.x = fract(uv.x + off);
    return uv;
}

vec2 mirror_warp(vec2 uv) {
    // Reflect UV across an axis that rotates with spectral centroid.
    // Blend strength spikes on pulses, creating stroboscopic mirror flashes.
    float drive     = u.mirror_intensity * (0.2 + FXA(FX_MIRROR, 0) * 0.5 + FXA(FX_MIRROR, 1) * 0.3);
    float axis_ang  = FXA(FX_MIRROR, 2) * 3.14159 + u.time * u.mirror_intensity * 0.15;
    vec2  c         = uv - 0.5;
    vec2  ax        = vec2(cos(axis_ang), sin(axis_ang));
    vec2  reflected = c - 2.0 * dot(c, ax) * ax;
    return clamp(mix(uv, reflected + 0.5, drive), 0.0, 1.0);
}

vec2 tunnel_warp(vec2 uv) {
    // Zoom and rotate toward the center; zoom driven by Loudness+pulse,
    // spin angle driven by spectral centroid.
    vec2  c    = uv - 0.5;
    float zoom = 1.0 + u.tunnel_intensity * (0.4 + FXA(FX_TUNNEL, 0) * 1.2 + FXA(FX_TUNNEL, 1) * 0.4);
    float spin = u.tunnel_intensity * FXA(FX_TUNNEL, 2) * 1.5;
    float cs   = cos(spin), sn = sin(spin);
    vec2  rot  = vec2(c.x * cs - c.y * sn, c.x * sn + c.y * cs);
    return clamp(rot / zoom + 0.5, 0.0, 1.0);
}

// ── Fractal UV warps ──────────────────────────────────────────────────────────

vec2 julia_warp_uv(vec2 uv) {
    const int MAX_ITER = 64;
    float range = mix(0.5, 8.0, u.julia_scale);
    vec2 z = (uv - 0.5) * vec2(u.viewport_ar, 1.0) * range;

    float orbit = FXA(FX_JULIA, 0) * 0.04;
    vec2  c     = vec2(u.julia_cx + cos(u.time * 0.6) * orbit,
                       u.julia_cy + sin(u.time * 0.6) * orbit);

    int iter = MAX_ITER;
    for (int i = 0; i < MAX_ITER; i++) {
        if (dot(z, z) > 4.0) { iter = i; break; }
        z = vec2(z.x*z.x - z.y*z.y + c.x, 2.0*z.x*z.y + c.y);
    }

    if (iter == MAX_ITER) return uv;  // interior: no displacement

    float log_zn  = log(dot(z, z)) * 0.5;
    float nu       = log(log_zn / log(2.0)) / log(2.0);
    float smooth_t = clamp((float(iter) + 1.0 - nu) / float(MAX_ITER), 0.0, 1.0);

    float angle = atan(z.y, z.x);
    return clamp(uv + vec2(cos(angle), sin(angle)) * smooth_t * u.julia_intensity * 0.18,
                 0.0, 1.0);
}

vec2 burning_ship_warp_uv(vec2 uv) {
    const int MAX_ITER = 64;
    float range = mix(0.5, 8.0, u.burning_ship_scale);
    vec2 c = (uv - 0.5) * vec2(u.viewport_ar, 1.0) * range - vec2(0.5, 0.0);
    c /= 1.0 + FXA(FX_BURNING_SHIP, 0) * 0.1;

    vec2 z    = vec2(0.0);
    int  iter = MAX_ITER;
    for (int i = 0; i < MAX_ITER; i++) {
        if (dot(z, z) > 4.0) { iter = i; break; }
        z = abs(z);
        z = vec2(z.x*z.x - z.y*z.y + c.x, 2.0*z.x*z.y + c.y);
    }

    if (iter == MAX_ITER) return uv;

    float t     = float(iter) / float(MAX_ITER);
    float angle = atan(z.y, z.x);
    return clamp(uv + vec2(cos(angle), sin(angle)) * t * u.burning_ship_intensity * 0.18,
                 0.0, 1.0);
}

vec2 newton_warp_uv(vec2 uv) {
    const int MAX_ITER = 48;
    float range = mix(0.5, 8.0, u.newton_scale);
    vec2 z = (uv - 0.5) * vec2(u.viewport_ar, 1.0) * range;

    int   root  = -1;
    float speed = 0.0;
    for (int i = 0; i < MAX_ITER; i++) {
        vec2 z2 = vec2(z.x*z.x - z.y*z.y,         2.0*z.x*z.y);
        vec2 f  = vec2(z2.x*z.x - z2.y*z.y - 1.0, z2.x*z.y + z2.y*z.x);
        vec2 df = 3.0 * z2;
        float d = dot(df, df) + 1e-10;
        z      -= vec2(dot(f, df), df.x*f.y - df.y*f.x) / d;

        float d0 = dot(z - vec2( 1.0,  0.0    ), z - vec2( 1.0,  0.0    ));
        float d1 = dot(z - vec2(-0.5,  0.86603), z - vec2(-0.5,  0.86603));
        float d2 = dot(z - vec2(-0.5, -0.86603), z - vec2(-0.5, -0.86603));
        if (d0 < 1e-4) { root = 0; speed = 1.0 - float(i) / float(MAX_ITER); break; }
        if (d1 < 1e-4) { root = 1; speed = 1.0 - float(i) / float(MAX_ITER); break; }
        if (d2 < 1e-4) { root = 2; speed = 1.0 - float(i) / float(MAX_ITER); break; }
    }

    if (root < 0) return uv;

    // The three roots are 120° apart; each basin displaces the UV toward its
    // root's angle, pulling the image into a three-fold symmetric pattern.
    float ang = float(root) * 2.09440;
    return clamp(uv + vec2(cos(ang), sin(ang)) * speed * u.newton_intensity * 0.14,
                 0.0, 1.0);
}

// ── Main ──────────────────────────────────────────────────────────────────────

// ── Voronoi (stained-glass mosaic) ──────────────────────────────────────────
// The nearest-seed field is precomputed on the GPU each frame by the Jump-Flood
// compute passes into u_voronoi_map: .xy = nearest seed uv, .z = seed id. Seeds
// live in a persistent buffer that either random-walks (Random mode) or tracks
// image features (Image modes), so the network genuinely rebuilds every frame and
// the per-pixel cost here is a handful of texture fetches regardless of density.
const float VOR_MAP_DIM = 1024.0;

vec3 vor_src(vec2 p, int mode) {
    p = clamp(p, 0.0, 1.0);
    // mode 2 = composite (previous frame's fully-composited output, the closest
    // sampleable "image + 3D + effects so far"); else the raw base image.
    return (mode >= 2) ? texture(u_feedback, p).rgb : src_sample(p).rgb;
}

vec3 apply_voronoi(vec3 base, vec2 uv) {
    int  mode = int(u.voronoi_mode + 0.5);
    vec2 s    = clamp(uv, 0.0, 1.0);
    vec4 m    = texture(u_voronoi_map, s);   // nearest-filtered
    if (m.z < 0.0) return base;              // no seed reached this pixel

    vec3  cell_col = vor_src(m.xy, mode);

    // Cell borders: a pixel is on an edge if any 4-neighbour in the map belongs to
    // a different seed. u_voronoi_map uses nearest filtering so the id compares
    // exactly.
    float texel = 1.0 / VOR_MAP_DIM;
    float id    = m.z;
    float e = 0.0;
    e += float(texture(u_voronoi_map, clamp(s + vec2( texel, 0.0), 0.0, 1.0)).z != id);
    e += float(texture(u_voronoi_map, clamp(s + vec2(-texel, 0.0), 0.0, 1.0)).z != id);
    e += float(texture(u_voronoi_map, clamp(s + vec2(0.0,  texel), 0.0, 1.0)).z != id);
    e += float(texture(u_voronoi_map, clamp(s + vec2(0.0, -texel), 0.0, 1.0)).z != id);
    float border = mix(1.0, 1.0 - clamp(e, 0.0, 1.0), clamp(u.voronoi_edge, 0.0, 1.0));

    vec3 vor = cell_col * border;
    return mix(base, vor, clamp(u.voronoi_intensity, 0.0, 1.0));
}

// See the forward declaration near fx_at() for the rationale. Applies the pure
// pointwise colour effects that are ordered before slot `before` to a freshly
// sampled tap, so neighbourhood effects operate on the graded image. Only
// position-independent colour ops are reapplied (warps ran in Phase 1; sampling
// and neighbourhood effects — glitch, chroma, glow, edge, emboss, morph, voronoi,
// scanlines, vignette, grain, trails — are intentionally skipped).
vec3 graded_tap(vec2 uv, int before) {
    vec3 c = src_sample(uv).rgb;
    for (int j = 0; j < FX_COUNT; j++) {
        if (j >= before) break;
        int  fx  = fx_at(j);
        vec3 pre = c;
        if      (fx == FX_HUE_SHIFT    && u.hue_shift_intensity    > 0.0) c = hue_shift(c);
        else if (fx == FX_SATURATION   && u.saturation_intensity   > 0.0) c = apply_saturation(c);
        else if (fx == FX_BRIGHTNESS   && u.brightness_intensity   > 0.0) c = apply_brightness(c);
        else if (fx == FX_POSTERIZE    && u.posterize_intensity    > 0.0) c = apply_posterize(c);
        else if (fx == FX_SOLARIZE     && u.solarize_intensity     > 0.0) c = apply_solarize(c);
        else if (fx == FX_DUOTONE      && u.duotone_intensity      > 0.0) c = apply_duotone(c);
        else if (fx == FX_CHANNEL_SWAP && u.channel_swap_intensity > 0.0) c = apply_channel_swap(c);
        else if (fx == FX_INVERT       && u.invert_intensity       > 0.0) c = apply_invert(c);
        else if (fx == FX_GREYSCALE    && u.greyscale_intensity    > 0.0) c = apply_greyscale(c);
        else if (fx == FX_LUT && u.lut_cfg.x > 0.0 && u.lut_cfg.y > 1.5)  c = apply_lut(c);
        // A masked or blended effect, composited as in the main loop (with the mask
        // taken at this fragment: the taps are close to it).
        if (fx_has_comp(fx)) c = fx_composite(fx, pre, c, mask_pos(), uv);
    }
    return c;
}

// Hypnosis spiral: the image swirls back and forth around the centre while
// Archimedean spiral bands rotate over it. hypno_phase (turns, mod 4) is
// integrated on the CPU from loudness + pulses, so the spin speeds up with the
// music; pulses also breathe the image inward and flash the centre.
vec3 apply_hypno(vec3 color, vec2 uv, int idx) {
    const float TAU = 6.2831853;
    float k = u.hypno_intensity;
    vec2  p = (uv - 0.5) * vec2(u.viewport_ar, 1.0);
    float r = length(p);
    float a = atan(p.y, p.x);

    float falloff = 1.0 - smoothstep(0.0, 0.9, r);
    float swirl   = k * (0.8 + 2.4 * u.hypno_twist) * falloff * falloff
                  * sin(TAU * u.hypno_phase * 0.25);
    // Pulse: env is 1 on the hit and decays, so everything below snaps
    // out on the hit and relaxes back.
    float env     = FXA(FX_HYPNO, 0);
    float pulse   = u.hypno_pulse * env;
    float breathe = 1.0 - k * (env * 0.12 + pulse * 0.22 + FXA(FX_HYPNO, 1) * 0.04);
    float ang = a + swirl;
    vec2  q   = vec2(cos(ang), sin(ang)) * (r * breathe) / vec2(u.viewport_ar, 1.0) + 0.5;
    vec3  img = graded_tap(clamp(q, 0.0, 1.0), idx);

    // Shrinking r in the band lookup pushes the spiral rings outward on the hit.
    float rs   = r * (1.0 - pulse * 0.35);
    float s    = u.hypno_arms * (a / TAU - u.hypno_phase) + rs * mix(2.0, 16.0, u.hypno_twist);
    float band = smoothstep(0.3, 0.7, 0.5 + 0.5 * sin(TAU * s));
    float contrast = clamp(u.hypno_overlay * (0.75 + 0.35 * env + 0.4 * pulse), 0.0, 1.0);
    vec3  sig = mix(img, img * mix(0.06 - 0.05 * pulse, 1.35 + 0.6 * pulse, band), contrast);
    sig += k * (env * 0.3 + pulse * 0.35) * (1.0 - smoothstep(0.0, 0.22 + 0.15 * pulse, r));

    // Shockwave ring that travels outward as the pulse envelope decays.
    float ring_r = (1.0 - env) * 0.9;
    float ring   = exp(-pow((r - ring_r) / 0.035, 2.0)) * pulse;
    sig += k * ring * 0.6;

    return mix(color, clamp(sig, 0.0, 1.0), k);
}

// Hypno rings: concentric rings whose centres each orbit the (drifting) pivot
// on a random off-centre axis at their own rate/direction, so rings slide
// against and through each other. The band is the smooth parity of how many
// rings enclose the pixel, giving clean alternating stripes even where they cross.
vec3 apply_rings(vec3 color, vec2 uv, int idx) {
    const float TAU = 6.2831853;
    float k     = u.rings_intensity;
    vec2  p     = (uv - 0.5) * vec2(u.viewport_ar, 1.0);
    float pulse = u.rings_pulse * FXA(FX_RINGS, 0);
    float t     = u.time;
    float seed  = u.rings_seed;

    vec2 pivot = u.rings_drift * 0.06
               * vec2(sin(t * 0.23 + seed * 1.7), cos(t * 0.19 + seed * 2.3));
    int   n       = int(u.rings_count + 0.5);
    float spacing = 1.05 / float(max(n, 1));
    float w       = 0.0015 + spacing * 0.04;

    float sum  = 0.0;
    float near = 1e9;
    for (int i = 0; i < 32; i++) {
        if (i >= n) break;
        float fi = float(i);
        float h1 = hash21(vec2(fi, seed));
        float h2 = hash21(vec2(fi + 17.3, seed));
        float h3 = hash21(vec2(fi + 41.9, seed));
        float rate = (h3 < 0.5 ? -1.0 : 1.0) * (0.5 + 1.5 * h2);
        float wob  = 1.0 + 0.3 * u.rings_drift * sin(t * (0.3 + h1) + fi * 1.3);
        float off  = u.rings_offset * spacing * (0.6 + 1.4 * h1) * (fi + 1.0) * 0.5 * wob;
        float ang  = TAU * (u.rings_phase * rate + h2);
        vec2  c    = pivot + off * vec2(cos(ang), sin(ang));
        float rad  = (fi + 1.0) * spacing * (1.0 + pulse * 0.25 * (fi + 1.0) / float(n));
        float d    = rad - length(p - c);
        sum  += smoothstep(-w, w, d);
        near  = min(near, abs(d));
    }
    float band = 0.5 - 0.5 * cos(3.14159265 * sum);

    vec2 dirp = p / max(length(p), 1e-4);
    vec2 q    = uv + dirp / vec2(u.viewport_ar, 1.0) * (band - 0.5) * 0.02 * k;
    vec3 img  = graded_tap(clamp(q, 0.0, 1.0), idx);

    float contrast = clamp(u.rings_overlay * (0.8 + 0.4 * pulse), 0.0, 1.0);
    vec3  sig = mix(img, img * mix(0.06 - 0.05 * pulse, 1.35 + 0.6 * pulse, band), contrast);
    sig += k * pulse * 0.5 * (1.0 - smoothstep(0.0, w * 4.0, near));

    return mix(color, clamp(sig, 0.0, 1.0), k);
}

// Checkerboard tunnel: polar checks mapped through 1/r so they recede to a
// vanishing point and stream toward the viewer as checker_phase (integrated on
// the CPU like hypno_phase) advances. The image is zoom-warped into the tunnel;
// pulses bulge the walls toward the viewer, throb the contrast and send a bright
// ring rushing outward.
vec3 apply_checker(vec3 color, vec2 uv, int idx) {
    const float TAU = 6.2831853;
    const float PI  = 3.14159265;
    float k     = u.checker_intensity;
    float env   = FXA(FX_CHECKER, 0);
    float pulse = u.checker_pulse * env;
    float t     = u.time;

    vec2 c = u.checker_curve * 0.18
           * vec2(sin(t * 0.37) + 0.4 * sin(t * 0.91), cos(t * 0.29) + 0.4 * sin(t * 0.73));
    vec2  p = (uv - 0.5) * vec2(u.viewport_ar, 1.0);
    vec2  d = p - c;
    float r = max(length(d), 1e-4);
    float a = atan(d.y, d.x);

    float bulge = 1.0 + pulse * 0.35 + FXA(FX_CHECKER, 1) * 0.08;
    float z     = mix(0.25, 2.5, u.checker_depth) / (r * bulge) + 2.0 * u.checker_phase;
    float segs  = 2.0 * floor(u.checker_segments * 0.5 + 0.5);
    float ua    = segs * (a / TAU) + u.checker_twist * z * 2.0;
    float s     = sin(PI * ua) * sin(PI * z * 2.0);
    float aa    = fwidth(s) * 1.5 + 1e-3;
    float check = smoothstep(-aa, aa, s);

    // Fade checks into the vanishing point where they alias.
    float vis = smoothstep(0.015, 0.12, r);
    float fog = mix(1.0, smoothstep(0.0, 0.45, r), u.checker_fog);

    float zoom = 1.0 - k * (0.15 + 0.12 * env + 0.25 * pulse);
    vec2  q    = (c + d * zoom) / vec2(u.viewport_ar, 1.0) + 0.5;
    vec3  img  = graded_tap(clamp(q, 0.0, 1.0), idx);

    float contrast = clamp(u.checker_overlay * (0.8 + 0.3 * env + 0.4 * pulse), 0.0, 1.0) * vis;
    vec3  sig = mix(img, img * mix(0.05 - 0.04 * pulse, 1.4 + 0.6 * pulse, check), contrast);
    sig *= fog;
    sig += k * (env * 0.25 + pulse * 0.4) * (1.0 - smoothstep(0.0, 0.08 + 0.1 * pulse, r));

    float ring_r = (1.0 - env) * 1.1;
    sig += k * pulse * 0.6 * exp(-pow((r - ring_r) / (0.03 + 0.05 * (1.0 - env)), 2.0));

    return mix(color, clamp(sig, 0.0, 1.0), k);
}

// Screen-down coordinates: on OpenGL uv.y = 0 is the bottom of the picture, on
// Vulkan the top. Effects with a real "down" work in to_down() space (its own
// inverse) and sample through down_tap().
vec2 to_down(vec2 uv) { return vec2(uv.x, u.y_up > 0.5 ? 1.0 - uv.y : uv.y); }
vec3 down_tap(vec2 p, int before) { return graded_tap(to_down(p), before); }

// Pixel melt: the image is quantised to square blocks, then randomly chosen
// blocks stretch into streaks that ooze down their column, fade and restart from
// a new block. Progress is a pure function of melt_phase (integrated on the CPU
// like hypno_phase) rather than of the previous frame, so scrubbing and export
// match the preview.
vec3 apply_melt(vec3 color, vec2 uv, int idx) {
    uv = to_down(uv);
    float k    = u.melt_intensity;
    float rows = floor(mix(120.0, 12.0, u.melt_size) + 0.5);
    vec2  grid = vec2(max(1.0, floor(rows * u.viewport_ar + 0.5)), rows);
    vec2  cell = min(floor(uv * grid), grid - 1.0);
    vec3  sig  = down_tap((cell + 0.5) / grid, idx);

    float reach = k * u.melt_smear * 1.2;
    int   drips = int(mix(3.0, 16.0, u.melt_density) + 0.5);
    for (int i = 0; i < 16; i++) {
        if (i >= drips) break;
        // Irrational stride: hash21 repeats every 10 columns on integer input.
        vec2  id   = vec2(cell.x * 0.618034 + 0.37, float(i) * 7.0 + 1.3);
        float life = 2.0 * u.melt_phase * mix(0.6, 1.4, hash21(id)) + hash21(id + 31.7);
        float t    = fract(life);
        vec2  roll = id + vec2(0.0, 131.0 + mod(floor(life), 997.0) * 0.173);

        float row   = floor(pow(hash21(roll), 1.3) * rows);
        float below = uv.y - (row + 1.0) / rows;
        float len   = reach * mix(0.35, 1.0, hash21(roll + 57.1)) * smoothstep(0.0, 0.8, t);
        if (cell.y < row || below > len) continue;

        // Solid at the source block, thinning toward the tip.
        float along = max(below, 0.0) / max(len, 1e-4);
        float alpha = smoothstep(0.0, 0.1, t) * (1.0 - smoothstep(0.75, 1.0, t))
                    * mix(1.0, 0.4, along);
        sig = mix(sig, down_tap((vec2(cell.x, row) + 0.5) / grid, idx), alpha);
    }
    return mix(color, sig, smoothstep(0.0, 0.25, k));
}

float vivid(vec3 c) {
    float hi = max(c.r, max(c.g, c.b));
    return 2.0 * hi - min(c.r, min(c.g, c.b)) + dot(c, vec3(0.299, 0.587, 0.114));
}

// Edge bleed: the screen is split into narrow lanes; each pixel looks up its lane
// for image edges and is painted with their colour if the run from that edge has
// reached it. Every lane crossfades two generations of runs half a cycle apart,
// so runs only ever flow downward and never visibly reset.
vec3 apply_bleed(vec3 color, vec2 uv, int idx) {
    const float STEP  = 1.0 / 72.0;
    const int   STEPS = 35;
    uv = to_down(uv);
    float k     = u.bleed_intensity;
    float lanes = floor(mix(260.0, 40.0, u.bleed_width) * u.viewport_ar / 1.78 + 0.5);
    float lane  = min(floor(uv.x * lanes), lanes - 1.0);
    float cx    = (lane + 0.5) / lanes;
    float lx    = (uv.x * lanes - lane) * 2.0 - 1.0;
    float tip   = sqrt(max(1.0 - lx * lx, 0.0));   // rounded drip ends

    float id    = lane * 0.618034 + 0.41;   // irrational stride, see apply_melt
    float life  = 1.5 * u.bleed_phase * mix(0.6, 1.4, hash21(vec2(id, 3.7)))
                + hash21(vec2(id, 11.3));
    float reach = 0.45 * mix(0.3, 1.0, k) * u.bleed_length;
    vec2  len, wt;
    for (int g = 0; g < 2; g++) {
        float l = life + 0.5 * float(g);
        float t = fract(l);
        float h = hash21(vec2(id, mod(floor(l), 997.0) + 71.0 * float(g)));
        len[g]  = reach * mix(0.12, 1.0, h) * mix(0.2, 1.0, t) * mix(0.8, 1.0, tip);
        wt[g]   = 0.5 - 0.5 * cos(6.2831853 * t);
    }
    float max_len = max(len.x, len.y);

    float th   = mix(0.6, 0.06, u.bleed_sens);
    float dx   = 0.003;
    float base = floor(uv.y / STEP);
    vec3  sig  = color;
    vec3  prev = vec3(0.0);
    bool  have_prev = false;
    // Farthest edge first, so nearer runs paint over older ones.
    // i = -1 looks one row ahead for a horizontal edge just above this pixel.
    for (int i = STEPS; i >= -1; i--) {
        float y = (base - float(i)) * STEP;
        float d = uv.y - y;
        if (y < 0.0 || d > max_len + 2.0 * STEP) continue;
        vec3 a = down_tap(vec2(clamp(cx - dx, 0.0, 1.0), min(y, 1.0)), idx);
        vec3 b = down_tap(vec2(clamp(cx + dx, 0.0, 1.0), min(y, 1.0)), idx);
        vec3 c = 0.5 * (a + b);
        // Side edge: run in the stronger of the two colours. Horizontal edge: run
        // in the colour above it, starting a step up so no gap shows below it.
        vec3  src = vivid(a) > vivid(b) ? a : b;
        float e   = distance(a, b);
        float ev  = have_prev ? distance(c, prev) : 0.0;
        if (ev > e) { e = ev; src = prev; d += STEP; }
        prev = c;
        have_prev = true;

        float s = smoothstep(th, th + 0.2, e);
        if (s <= 0.0) continue;
        vec2  f     = 1.0 - smoothstep(len * 0.7, len + 1e-4, vec2(d));
        float alpha = s * dot(wt, f) * smoothstep(0.0, STEP, d);
        float luma  = dot(src, vec3(0.299, 0.587, 0.114));
        vec3  ink   = clamp(mix(vec3(luma), src, 1.0 + u.bleed_ink) * (1.0 - 0.65 * u.bleed_ink), 0.0, 1.0);
        sig = mix(sig, ink, alpha);
    }
    return mix(color, sig, smoothstep(0.0, 0.25, k));
}

// Bad analogue TV reception. `bad` grows with the music's energy (scaled by
// reactivity) and every artefact — line jitter, tearing, multipath ghost,
// chroma loss, snow, rolling interference bar, signal dropouts — scales with it.
// Taps go through graded_tap() so earlier pointwise colour effects survive.
vec3 apply_tv(vec3 color, vec2 uv, int idx) {
    float flick  = FXA(FX_TV, 2);
    float energy = clamp(FXA(FX_TV, 0) * 0.7 + FXA(FX_TV, 1) * 0.35 + flick * 0.35, 0.0, 1.5);
    // Hits add a sharp burst on top that decays over ~a quarter second.
    float hit    = u.tv_intensity * u.tv_hit * FXA(FX_TV, 3);
    float bad    = u.tv_intensity * mix(1.0, energy, u.tv_reactivity) + hit * 1.3;
    if (bad <= 0.001) return color;

    float t  = u.time;
    float tf = floor(t * 30.0);

    // Hits knock the vertical hold: the frame slips/rolls for the hit.
    float vjit = (hash21(vec2(tf, 3.1)) - 0.5) * 0.03 * bad * bad
               + flick * bad * 0.06 * (hash21(vec2(tf, 5.7)) - 0.5)
               + hit * hit * 0.25 * (hash21(vec2(tf, 8.3)) - 0.5);

    float line   = floor(uv.y * 240.0);
    float jit    = (hash21(vec2(line, tf)) - 0.5) * 0.008 * bad;
    float wob    = sin(uv.y * 18.0 + t * 7.0) * 0.004 * bad;
    float band_y = fract(t * 0.23);
    float band   = 1.0 - smoothstep(0.0, 0.07, abs(uv.y - band_y));
    float tear   = (band * bad + hit * 0.6) * (hash21(vec2(line, tf + 1.0)) - 0.3) * 0.06;

    vec2 suv = vec2(clamp(uv.x + jit + wob + tear, 0.0, 1.0), fract(uv.y + vjit));
    vec3 sig = graded_tap(suv, idx);

    vec3 ghost = graded_tap(clamp(suv + vec2(0.015 + 0.012 * bad, 0.0), 0.0, 1.0), idx);
    sig = mix(sig, sig * 0.7 + ghost * 0.45, clamp(bad * 0.6, 0.0, 0.6));

    const vec3 kLuma = vec3(0.299, 0.587, 0.114);
    vec3  csmp   = graded_tap(clamp(suv + vec2(0.006 * bad, 0.0), 0.0, 1.0), idx);
    float luma   = dot(sig, kLuma);
    vec3  chroma = csmp - vec3(dot(csmp, kLuma));
    sig = vec3(luma) + chroma * clamp(1.0 - bad * 0.55, 0.0, 1.0);

    vec2  g    = floor(uv * vec2(u.viewport_ar * 360.0, 360.0));
    float snow = hash21(g + vec2(tf * 17.0, tf * 31.0));
    float drop = step(hash21(vec2(tf, 91.7)),
                      bad * bad * 0.06 + flick * bad * 0.12 + hit * hit * 0.5);
    float snow_amt = max(clamp(bad * 0.4 + band * bad * 0.3, 0.0, 0.95), drop * 0.9);
    sig = mix(sig, vec3(snow), snow_amt);

    float bar = 1.0 - smoothstep(0.0, 0.12, abs(fract(uv.y + t * 0.12) - 0.5));
    sig += bar * 0.12 * bad;
    sig *= mix(1.0, 0.82 + 0.18 * sin(gl_FragCoord.y * 3.14159), clamp(bad * 0.5, 0.0, 1.0));
    sig  = sig * (1.0 - 0.15 * bad) + 0.05 * bad;

    return mix(color, clamp(sig, 0.0, 1.0), smoothstep(0.0, 0.15, bad));
}

// Layer i's weight at this fragment: opacity (with its fade), pulsed by the music,
// times its mask.
float layer_weight(int i, vec2 p) {
    vec4 c = u.layer_cfg[i], e = u.layer_ext[i];
    if (e.z < 0.5 || c.x <= 0.0) return 0.0;
    vec4  au = u.fx_audio[LAYER_AUDIO + i];
    float w = c.x * mix(1.0, clamp(0.35 + 0.9 * au.x + 0.5 * au.y, 0.0, 1.0), e.w);
    int m = int(abs(c.z) + 0.5) - 1;
    if (m >= 0 && m < MASK_COUNT && mask_shape(m) != MASK_OFF) {
        // The luma key looks at the main picture under the layer.
        vec3  under = sample_positioned(u_image, frag_uv, u.image_ar, u.pan_x, u.pan_y,
                                        u.zoom_scale).rgb;
        float cov   = mask_cover(m, p, under, frag_uv, 0.0);
        w *= c.z < 0.0 ? 1.0 - cov : cov;
    }
    return w;
}

// ── Depth effects ─────────────────────────────────────────────────────────────

// Depth Fog: fog of a colour that thickens with distance between Start and End,
// optionally lying lower in the frame. Audio: 0 thickens it (level), 1 rolls it
// in nearer on each hit.
vec3 apply_depth_fog(vec3 c, vec2 uv) {
    if (!have_depth(u.fog_cfg3.x)) return c;
    float react = u.fog_cfg3.y;
    float d     = effect_depth(u.fog_cfg3.x, uv);
    float start = u.fog_cfg.z - 0.35 * react * FXA(FX_DEPTH_FOG, 1);
    float end   = max(u.fog_cfg.w, start + 1e-3);
    float t     = clamp((d - start) / (end - start), 0.0, 1.0);
    float dens  = u.fog_cfg.y * 6.0 * (1.0 + 1.5 * react * FXA(FX_DEPTH_FOG, 0));
    float f     = 1.0 - exp(-dens * t * t);
    // Height falloff: thick at the bottom of the frame, thin at the top.
    float y     = mask_pos().y;
    f *= mix(1.0, smoothstep(-0.1, 1.0, y), u.fog_cfg2.w);
    return mix(c, u.fog_cfg2.rgb, clamp(f * u.fog_cfg.x, 0.0, 1.0));
}

// Depth Parallax: the picture as a surface at its depths, seen by a camera that
// pushes in, orbits or sways; near parts move most. Each output position marches
// along the line of source points that could land on it, from the nearest depth
// to the farthest, and takes the first surface that reaches it: near things cover
// what is behind them, and a revealed gap shows the surface behind it stretched,
// never black.
vec2 parallax_source(vec2 q, vec2 shift, float push, float n) {
    const vec2 c = vec2(0.5);
    return c + (q - c - shift * n) / (1.0 + 2.0 * push * n);
}
// The nearness the parallax moves by: Model Depth with its soft edges snapped to
// the near or the far side, so an edge does not stretch into a rubber sheet when
// the move uncovers what is behind it.
float parallax_nearness(vec2 s) {
    s = clamp(s, 0.0, 1.0);
    if (u.par_cfg.w > 0.5) return 1.0 - luma_depth_at(s);
    // The model's edges are soft over a few texels: look 3 texels around.
    vec2  o  = 3.0 / vec2(textureSize(u_depth, 0));
    float d  = depth_map(s), lo = d, hi = d;
    for (int i = 0; i < 8; ++i) {
        float ang = float(i) * 0.785398;
        float t   = depth_map(s + o * vec2(cos(ang), sin(ang)));
        lo = min(lo, t);
        hi = max(hi, t);
    }
    if (hi - lo > 0.12) d = d > 0.5 * (lo + hi) ? hi : lo;
    return 1.0 - d;
}
// A far surface right beside a near thing's edge still holds that edge's fringe
// (the picture's edge falls a texel or two outside the model's). Where the move
// uncovers it, the fringe would stay behind as a thin line along the gap, so such
// a point is read a few texels farther from the edge, as the gap fill is; never
// farther than the move spreads things apart, so the still picture is unchanged.
// True when no point 1.5 texels around p is nearer than depth d by an edge's jump.
bool parallax_edge_clear(vec2 p, float d, vec2 texel) {
    for (int i = 0; i < 8; ++i) {
        vec2 dir = vec2(cos(float(i) * 0.785398), sin(float(i) * 0.785398));
        if (d - depth_map(clamp(p + texel * 1.5 * dir, 0.0, 1.0)) > 0.12) return false;
    }
    return d - depth_map(clamp(p, 0.0, 1.0)) <= 0.12;
}
vec2 parallax_clear_edge(vec2 s, float spread) {
    const float CLEAR = 6.0;   // texels, as the gap fill keeps clear of the edge
    if (spread < 0.25) return s;
    vec2  texel = 1.0 / vec2(textureSize(u_depth, 0));
    float d     = depth_map(clamp(s, 0.0, 1.0));
    for (int ring = 1; ring <= 4; ++ring) {
        float r      = 1.5 * float(ring);
        vec2  toward = vec2(0.0);
        for (int i = 0; i < 8; ++i) {
            vec2  dir = vec2(cos(float(i) * 0.785398), sin(float(i) * 0.785398));
            float t   = depth_map(clamp(s + texel * r * dir, 0.0, 1.0));
            if (d - t > 0.12) toward += dir * (d - t);
        }
        if (dot(toward, toward) > 0.0) {
            // In a narrow gap (sky between branches) the full push would cross to
            // the fringe on its far side: take the longest push that lands clear.
            vec2 away = -normalize(toward) * texel;
            for (float clear = min(CLEAR + 1.5 - r, spread); clear >= 1.0; clear *= 0.5)
                if (parallax_edge_clear(s + away * clear, d, texel)) return s + away * clear;
            return s;
        }
    }
    return s;
}
vec2 depth_parallax_uv(vec2 uv) {
    if (!have_depth(u.par_cfg.w)) return uv;
    float amt   = u.par_cfg.x * 0.08 * (1.0 + 1.5 * u.par_cfg2.x * FXA(FX_DEPTH_PARALLAX, 0));
    float ph    = u.par_cfg.z;
    int   mode  = int(u.par_cfg.y + 0.5);
    float push  = 0.0;
    vec2  shift = vec2(0.0);
    if (mode == 0)      push  = 0.5 - 0.5 * cos(ph);                     // push in and back
    else if (mode == 1) shift = vec2(cos(ph), 0.6 * sin(ph));            // orbit
    else                shift = vec2(sin(ph), 0.0);                      // sway
    push += u.par_cfg2.x * FXA(FX_DEPTH_PARALLAX, 1);                    // a lunge on the hit
    shift *= amt * vec2(1.0 / u.viewport_ar, 1.0);
    push  *= amt;
    // Zoom in a little so the moved frame keeps its edges covered.
    vec2 q = u.par_cfg2.z > 0.5 ? (uv - 0.5) / (1.0 + 1.2 * amt) + 0.5 : uv;
    // March the nearness n of the source point from 1 (nearest) down: the surface is
    // met where nearness(s(n)) - n crosses zero smoothly. Where it jumps across (the
    // edge of something near), the line passes behind that thing, so the march goes
    // on; if nothing further is met, the far side of the jump fills the gap.
    const int   N    = 20;
    const float step = 1.0 / float(N);
    float n_prev = 1.0;
    float g_prev = parallax_nearness(parallax_source(q, shift, push, 1.0)) - 1.0;
    if (g_prev >= 0.0) return clamp(parallax_source(q, shift, push, 1.0), 0.0, 1.0);
    float hi = -1.0, lo = 0.0, behind = -1.0;
    for (int i = 1; i <= N; ++i) {
        float n = 1.0 - float(i) * step;
        float g = parallax_nearness(parallax_source(q, shift, push, n)) - n;
        if (g >= 0.0 && g_prev < 0.0) {
            if (g - g_prev < 2.0 * step) { hi = n_prev; lo = n; break; }
            if (behind < 0.0) behind = n_prev;   // the far side of a near thing's edge
        }
        n_prev = n;
        g_prev = g;
    }
    if (hi < 0.0) {
        // Uncovered: what lies just behind the near thing's edge, a few texels clear of
        // it so the edge itself does not smear across the gap.
        vec2 b0  = parallax_source(q, shift, push, max(behind, 0.0));
        vec2 b1  = parallax_source(q, shift, push, max(behind - step, 0.0));
        vec2 dir = b0 - b1;
        float l  = length(dir);
        if (l > 1e-6) b0 += dir / l * 6.0 / vec2(textureSize(u_depth, 0));
        return clamp(b0, 0.0, 1.0);
    }
    for (int i = 0; i < 5; ++i) {   // refine the crossing
        float m = 0.5 * (hi + lo);
        if (parallax_nearness(parallax_source(q, shift, push, m)) >= m) lo = m; else hi = m;
    }
    float hit = lo;
    vec2  s   = parallax_source(q, shift, push, hit);
    if (u.par_cfg.w < 0.5) {
        // How far the move carries near things over far ones here, in texels: the
        // width of the gaps it can open.
        vec2  texel  = 1.0 / vec2(textureSize(u_depth, 0));
        float spread = length((parallax_source(q, shift, push, 1.0)
                             - parallax_source(q, shift, push, 0.0)) / texel);
        s = parallax_clear_edge(s, spread);
    }
    return clamp(s, 0.0, 1.0);
}

// Depth of Field: the circle of confusion grows with the distance from the focus
// depth (the bias weights the near or the far side). A gather blur: each tap
// counts if its own circle reaches this pixel, and a tap behind this pixel only
// within this pixel's circle, so a sharp foreground keeps its edges against a
// blurred background while a blurred foreground spreads over what is behind it.
float dof_coc(float d, float focus) {
    float b = clamp(u.dof_cfg.z, -1.0, 1.0);
    float k = d < focus ? 1.0 - b : 1.0 + b;
    return clamp(abs(d - focus) * 4.0, 0.0, 1.0) * k;
}
vec3 depth_of_field(vec2 uv) {
    vec3 c0 = src_sample(uv).rgb;
    if (!have_depth(u.dof_cfg.w)) return c0;
    float focus = mix(u.dof_cfg.x, u.dof_cfg2.y, clamp(u.dof_cfg2.x * u.dof_cfg2.z, 0.0, 1.0));
    float rmax  = u.dof_cfg.y * 0.035;                    // largest circle, share of the height
    if (rmax <= 1e-5) return c0;
    vec2  px    = vec2(1.0 / u.viewport_ar, 1.0);
    float d0    = effect_depth(u.dof_cfg.w, uv);
    float r0    = rmax * dof_coc(d0, focus);
    float soft  = rmax * 0.08 + 1e-4;
    float w0    = 1.0 / max(r0 * r0, soft * soft);
    vec3  sum   = c0 * w0;
    float wsum  = w0;
    float rot   = fract(sin(dot(uv, vec2(12.9898, 78.233))) * 43758.5453) * 6.2832;
    const int N = 64;
    for (int i = 0; i < N; ++i) {
        float rad = sqrt((float(i) + 0.5) / float(N)) * rmax;
        float ang = float(i) * 2.39996 + rot;
        vec2  tuv = uv + px * rad * vec2(cos(ang), sin(ang));
        float d   = effect_depth(u.dof_cfg.w, tuv);
        float r   = rmax * dof_coc(d, focus);
        float reach = d > d0 ? min(r, r0) : r;
        float w   = clamp((reach - rad) / soft + 0.5, 0.0, 1.0) / max(reach * reach, soft * soft);
        sum  += src_sample(tuv).rgb * w;
        wsum += w;
    }
    return sum / wsum;
}

#define ENSURE_SAMPLED() \
    if (!sampled) { color = mix(src_sample( uv), texture(u_feedback, uv_fb), warp_fb); sampled = true; }

#define FB_BLEND(fb_param) \
    if ((fb_param) > 0.0) color.rgb = mix(color.rgb, texture(u_feedback, uv_fb).rgb, (fb_param));

// The colour effect `fx` at place `i` of the list, on `color` (sampled first if no
// effect above has). False when it is off or not a colour effect handled here.
bool apply_color_fx(int fx, int i, inout vec4 color, inout bool sampled,
                    vec2 uv, vec2 uv_fb, float warp_fb, vec2 mp) {
    bool hit = true;
    if (fx == FX_HUE_SHIFT && u.hue_shift_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.hue_shift_feedback) color.rgb = hue_shift(color.rgb);
    }
    else if (fx == FX_SATURATION && u.saturation_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.saturation_feedback) color.rgb = apply_saturation(color.rgb);
    }
    else if (fx == FX_BRIGHTNESS && u.brightness_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.brightness_feedback) color.rgb = apply_brightness(color.rgb);
    }
    else if (fx == FX_POSTERIZE && u.posterize_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.posterize_feedback) color.rgb = apply_posterize(color.rgb);
    }
    else if (fx == FX_SOLARIZE && u.solarize_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.solarize_feedback) color.rgb = apply_solarize(color.rgb);
    }
    else if (fx == FX_DUOTONE && u.duotone_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.duotone_feedback) color.rgb = apply_duotone(color.rgb);
    }
    else if (fx == FX_CHANNEL_SWAP && u.channel_swap_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.channel_swap_feedback) color.rgb = apply_channel_swap(color.rgb);
    }
    else if (fx == FX_GLOW && u.glow_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.glow_feedback) color.rgb = apply_glow(color.rgb, uv, uv_fb, i);
    }
    else if (fx == FX_EDGE_GLOW && u.edge_glow_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.edge_glow_feedback) color.rgb = apply_edge_glow(color.rgb, uv, uv_fb, i);
    }
    else if (fx == FX_EMBOSS && u.emboss_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.emboss_feedback) color.rgb = apply_emboss(color.rgb, uv, uv_fb, i);
    }
    else if (fx == FX_MORPH && u.morph_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.morph_feedback) color.rgb = apply_morph(color.rgb, uv, uv_fb, i);
    }
    else if (fx == FX_VORONOI && u.voronoi_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.voronoi_feedback) color.rgb = apply_voronoi(color.rgb, uv);
    }
    else if (fx == FX_INVERT && u.invert_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.invert_feedback) color.rgb = apply_invert(color.rgb);
    }
    else if (fx == FX_GREYSCALE && u.greyscale_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.greyscale_feedback) color.rgb = apply_greyscale(color.rgb);
    }
    else if (fx == FX_TV && u.tv_intensity > 0.0) {
        ENSURE_SAMPLED() color.rgb = apply_tv(color.rgb, uv, i); FB_BLEND(u.tv_feedback)
    }
    else if (fx == FX_HYPNO && u.hypno_intensity > 0.0) {
        ENSURE_SAMPLED() color.rgb = apply_hypno(color.rgb, uv, i); FB_BLEND(u.hypno_feedback)
    }
    else if (fx == FX_RINGS && u.rings_intensity > 0.0) {
        ENSURE_SAMPLED() color.rgb = apply_rings(color.rgb, uv, i); FB_BLEND(u.rings_feedback)
    }
    else if (fx == FX_CHECKER && u.checker_intensity > 0.0) {
        ENSURE_SAMPLED() color.rgb = apply_checker(color.rgb, uv, i); FB_BLEND(u.checker_feedback)
    }
    else if (fx == FX_MELT && u.melt_intensity > 0.0) {
        ENSURE_SAMPLED() color.rgb = apply_melt(color.rgb, uv, i); FB_BLEND(u.melt_feedback)
    }
    else if (fx == FX_BLEED && u.bleed_intensity > 0.0) {
        ENSURE_SAMPLED() color.rgb = apply_bleed(color.rgb, uv, i); FB_BLEND(u.bleed_feedback)
    }
    else if (fx == FX_SCANLINES && u.scanline_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.scanline_feedback) color.rgb = apply_scanlines(color.rgb, uv);
    }
    else if (fx == FX_VIGNETTE && u.vignette_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.vignette_feedback) color.rgb = apply_vignette(color.rgb, uv);
    }
    else if (fx == FX_FILM_GRAIN && u.film_grain_intensity > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.film_grain_feedback) color.rgb = apply_film_grain(color.rgb, uv);
    }
    else if (fx == FX_GRADIENT_MAP && u.grad_cfg.x > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.grad_cfg2.w) color.rgb = apply_gradient_map(color.rgb, mp, uv);
    }
    else if (fx == FX_LUT && u.lut_cfg.x > 0.0 && u.lut_cfg.y > 1.5) {
        ENSURE_SAMPLED() FB_BLEND(u.lut_cfg.z) color.rgb = apply_lut(color.rgb);
    }
    else if (fx == FX_MASK_GLOW && u.glow_cfg.x > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.glow_cfg.z) color.rgb = apply_mask_glow(color.rgb, mp, uv);
    }
    else if (fx == FX_DEPTH_FOG && u.fog_cfg.x > 0.0) {
        ENSURE_SAMPLED() FB_BLEND(u.fog_cfg3.z) color.rgb = apply_depth_fog(color.rgb, uv);
    }
    else hit = false;
    return hit;
}

// The colour effects above place `upto` at uv. A Glitch or Chroma Split among them
// applies only where no colour effect is above it (shaders cannot recurse).
vec4 chain_to(vec2 uv, vec2 uv_fb, float warp_fb, vec2 mp, int upto) {
    vec4 color   = vec4(0.0);
    bool sampled = false;
    for (int i = 0; i < FX_COUNT; i++) {
        if (i >= upto) break;
        int  fx  = fx_at(i);
        bool was = sampled;
        vec3 pre = was ? color.rgb : vec3(0.0);
        bool hit = true;
        if (fx == FX_GLITCH && u.glitch_intensity > 0.0 && !sampled) {
            color = apply_glitch(uv, uv_fb); sampled = true;
        }
        else if (fx == FX_CHROMATIC && u.chromatic_intensity > 0.0 && !sampled) {
            color = apply_chromatic(uv, uv_fb); sampled = true;
        }
        else if (fx == FX_GLITCH || fx == FX_CHROMATIC) hit = false;
        else hit = apply_color_fx(fx, i, color, sampled, uv, uv_fb, warp_fb, mp);
        if (hit && fx_has_comp(fx)) {
            if (!was) pre = mix(src_sample(uv), texture(u_feedback, uv_fb), warp_fb).rgb;
            color.rgb = fx_composite(fx, pre, color.rgb, mp, uv);
        }
    }
    ENSURE_SAMPLED()
    return color;
}

// Like sample_split, from the output of the colour effects above place `upto`.
vec4 chain_split(vec2 uv, vec2 uv_fb, vec2 dr, vec2 dg, vec2 db, float fb,
                 float warp_fb, vec2 mp, int upto) {
    vec2 ur = clamp(uv + dr, 0.0, 1.0), ug = clamp(uv + dg, 0.0, 1.0), ub = clamp(uv + db, 0.0, 1.0);
    vec2 fr = clamp(uv_fb + dr, 0.0, 1.0), fg = clamp(uv_fb + dg, 0.0, 1.0), fbb = clamp(uv_fb + db, 0.0, 1.0);
    vec4 g = chain_to(ug, fg, warp_fb, mp, upto);
    vec4 c = vec4(chain_to(ur, fr, warp_fb, mp, upto).r, g.g,
                  chain_to(ub, fbb, warp_fb, mp, upto).b, g.a);
    return split_feedback(c, uv_fb, dr, dg, db, fb);
}

void main() {
    // A stage pass: blend a stage's result (u_image) over the picture before it
    // (u_image_b) through its mask, or run Depth of Field over the picture.
    if (u.stage_cfg.x > 2.5) {   // the Luma Depth that Depth of Field reads
        out_color = vec4(vec3(luma_depth_at(frag_uv)), 1.0);
        return;
    }
    if (u.stage_cfg.x > 0.5) {
        vec2 suv = frag_uv;
        vec2 p   = mask_pos();
        vec3 pre = sample_positioned(u_image_b, suv, u.image_ar, 0.0, 0.0, 1.0).rgb;
        vec3 post;
        if (u.stage_cfg.x > 1.5) {
            pre  = src_sample(suv).rgb;
            post = depth_of_field(suv);
        } else {
            post = src_sample(suv).rgb;
        }
        vec4 sc = u.stage_comp;
        bool comp = sc.x > 0.5 || sc.z > 0.5 || sc.w > 0.0;
        out_color = vec4(comp ? comp_apply(sc, pre, post, p, suv) : post, 1.0);
        return;
    }
    vec2 uv = frag_uv;

    // Cinematic (global animated) zoom/pan stays here; per-source pan/zoom and
    // aspect-fit are applied inside sample_positioned() so each image (and each
    // side of a crossfade) is framed independently.
    uv = (uv - 0.5) / u.cinematic_zoom + 0.5;
    uv -= vec2(u.cinematic_pan_x, u.cinematic_pan_y);

    vec2 fb_uv = vec2(u.fb_uv_offset_x + frag_uv.x * u.fb_uv_scale_x,
                      u.fb_uv_offset_y + frag_uv.y * u.fb_uv_scale_y);

    vec2  uv_fb   = fb_uv;
    float warp_fb = 0.0;

    int  fx_count = int(u.effect_order[0].x);
    vec2 mp       = mask_pos();
    for (int i = 0; i < LAYER_COUNT; i++) g_layer_w[i] = layer_weight(i, mp);
    vec2 uv_layers = uv;  // the frame position, before the warps

    // Phase 1: UV warps in user-specified order.
    for (int i = 0; i < FX_COUNT; i++) {
        if (i >= fx_count) break;
        int  fx  = fx_at(i);
        vec2 uv0 = uv, fb0 = uv_fb;
        bool hit = true;

        if (fx == FX_JULIA && u.julia_intensity > 0.0) {
            uv = julia_warp_uv(uv); uv_fb = julia_warp_uv(uv_fb);
            warp_fb = max(warp_fb, u.julia_feedback);
        }
        else if (fx == FX_BURNING_SHIP && u.burning_ship_intensity > 0.0) {
            uv = burning_ship_warp_uv(uv); uv_fb = burning_ship_warp_uv(uv_fb);
            warp_fb = max(warp_fb, u.burning_ship_feedback);
        }
        else if (fx == FX_NEWTON && u.newton_intensity > 0.0) {
            uv = newton_warp_uv(uv); uv_fb = newton_warp_uv(uv_fb);
            warp_fb = max(warp_fb, u.newton_feedback);
        }
        else if (fx == FX_BARREL && u.barrel_intensity > 0.0) {
            uv = barrel_warp(uv); uv_fb = barrel_warp(uv_fb);
            warp_fb = max(warp_fb, u.barrel_feedback);
        }
        else if (fx == FX_ZOOM && u.zoom_intensity > 0.0) {
            uv = zoom_pulse(uv); uv_fb = zoom_pulse(uv_fb);
            warp_fb = max(warp_fb, u.zoom_feedback);
        }
        else if (fx == FX_WAVE && u.wave_intensity > 0.0) {
            uv = wave_warp(uv); uv_fb = wave_warp(uv_fb);
            warp_fb = max(warp_fb, u.wave_feedback);
        }
        else if (fx == FX_DISPLACEMENT && u.displacement_intensity > 0.0) {
            uv = displacement_warp(uv); uv_fb = displacement_warp(uv_fb);
            warp_fb = max(warp_fb, u.displacement_feedback);
        }
        else if (fx == FX_PERLIN && u.perlin_intensity > 0.0) {
            uv = perlin_warp(uv); uv_fb = perlin_warp(uv_fb);
            warp_fb = max(warp_fb, u.perlin_feedback);
        }
        else if (fx == FX_RIPPLE && u.ripple_intensity > 0.0) {
            uv = ripple_warp(uv); uv_fb = ripple_warp(uv_fb);
            warp_fb = max(warp_fb, u.ripple_feedback);
        }
        else if (fx == FX_POLAR && u.polar_intensity > 0.0) {
            uv = polar_warp(uv); uv_fb = polar_warp(uv_fb);
            warp_fb = max(warp_fb, u.polar_feedback);
        }
        else if (fx == FX_TWIST && u.twist_intensity > 0.0) {
            uv = twist_warp(uv); uv_fb = twist_warp(uv_fb);
            warp_fb = max(warp_fb, u.twist_feedback);
        }
        else if (fx == FX_SHATTER && u.shatter_intensity > 0.0) {
            uv = shatter_warp(uv); uv_fb = shatter_warp(uv_fb);
            warp_fb = max(warp_fb, u.shatter_feedback);
        }
        else if (fx == FX_MIRROR && u.mirror_intensity > 0.0) {
            uv = mirror_warp(uv); uv_fb = mirror_warp(uv_fb);
            warp_fb = max(warp_fb, u.mirror_feedback);
        }
        else if (fx == FX_TUNNEL && u.tunnel_intensity > 0.0) {
            uv = tunnel_warp(uv); uv_fb = tunnel_warp(uv_fb);
            warp_fb = max(warp_fb, u.tunnel_feedback);
        }
        else if (fx == FX_PIXELATE && u.pixelate_intensity > 0.0) {
            uv = pixelate_uv(uv); uv_fb = pixelate_uv(uv_fb);
            warp_fb = max(warp_fb, u.pixelate_feedback);
        }
        else if (fx == FX_SLICES && u.slice_cfg.x > 0.0) {
            uv = slice_warp(uv); uv_fb = slice_warp(uv_fb);
            warp_fb = max(warp_fb, u.slice_cfg2.y);
        }
        else if (fx == FX_DEPTH_PARALLAX && u.par_cfg.x > 0.0) {
            uv = depth_parallax_uv(uv);
            warp_fb = max(warp_fb, u.par_cfg2.y);
        }
        else if (fx == FX_KALEIDOSCOPE && u.kaleidoscope_intensity > 0.0) {
            uv = kaleidoscope_uv(uv); uv_fb = kaleidoscope_uv(uv_fb);
            warp_fb = max(warp_fb, u.kaleidoscope_feedback);
        }
        else hit = false;

        // A masked warp moves the picture only inside its mask.
        if (hit && fx_has_comp(fx)) {
            float w = fx_weight(fx, mp, vec3(-1.0), uv0);
            uv    = mix(uv0, uv, w);
            uv_fb = mix(fb0, uv_fb, w);
        }
    }

    uv    = clamp(uv,    0.0, 1.0);
    uv_fb = clamp(uv_fb, 0.0, 1.0);

    // Phase 2: sampling + color effects in user-specified order.
    vec4 color;
    bool sampled = false;

    for (int i = 0; i < FX_COUNT; i++) {
        if (i >= fx_count) break;
        int  fx  = fx_at(i);
        bool was = sampled;
        vec3 pre = was ? color.rgb : vec3(0.0);
        bool hit = true;

        // Glitch and Chroma Split move the channels of the picture: below other
        // colour effects, they take those effects' output at the moved positions.
        if (fx == FX_GLITCH && u.glitch_intensity > 0.0) {
            if (!sampled) color = apply_glitch(uv, uv_fb);
            else {
                vec2 dr, dg, db;
                glitch_offsets(uv, dr, dg, db);
                color = chain_split(uv, uv_fb, dr, dg, db, u.glitch_feedback, warp_fb, mp, i);
            }
            sampled = true;
        }
        else if (fx == FX_CHROMATIC && u.chromatic_intensity > 0.0) {
            if (!sampled) color = apply_chromatic(uv, uv_fb);
            else {
                vec2 dr, dg, db;
                chroma_offsets(uv, dr, dg, db);
                color = chain_split(uv, uv_fb, dr, dg, db, u.chromatic_feedback, warp_fb, mp, i);
            }
            sampled = true;
        }
        else hit = apply_color_fx(fx, i, color, sampled, uv, uv_fb, warp_fb, mp);

        // Masked or blended effect: composite its result over the picture before it.
        if (hit && fx_has_comp(fx)) {
            if (!was) pre = mix(src_sample(uv), texture(u_feedback, uv_fb), warp_fb).rgb;
            color.rgb = fx_composite(fx, pre, color.rgb, mp, uv);
        }
    }

    ENSURE_SAMPLED()

#undef FB_BLEND
#undef ENSURE_SAMPLED

    if (u.feedback_intensity > 0.0) {
        vec3  prev  = texture(u_feedback, fb_uv).rgb;
        float decay = 1.0 - u.feedback_intensity * (0.05 + FXA(FX_TRAILS, 0) * 0.4);
        color.rgb   = mix(color.rgb, prev * decay, u.feedback_intensity * 0.9);
    }

    // Layers over the effects.
    color.rgb = composite_layers(color.rgb, uv_layers, 1.0);

    // Mask view: the chosen mask over a dimmed picture, for setting it up; or all
    // of them, each in its own tint with a thin line along its edge.
    int view = int(u.glow_cfg.w + 0.5) - 1;
    if (view >= 0 && view < MASK_COUNT && mask_shape(view) != MASK_OFF) {
        float cov = mask_cover(view, mp, color.rgb, uv, 0.0);
        color.rgb = mix(color.rgb * 0.2, color.rgb, cov) + 0.18 * cov * vec3(1.0, 0.25, 0.6);
    } else if (view == MASK_COUNT) {
        const vec3 tints[3] = vec3[3](vec3(1.0, 0.25, 0.6), vec3(0.2, 0.85, 1.0),
                                      vec3(1.0, 0.7, 0.15));
        vec3  base = color.rgb, tint = vec3(0.0), line = vec3(0.0);
        float lit = 0.0, edge = 0.0;
        for (int m = 0; m < MASK_COUNT; m++) {
            if (mask_shape(m) == MASK_OFF) continue;
            float cov = mask_cover(m, mp, base, uv, 0.0);
            lit   = max(lit, cov);
            tint += 0.18 * cov * tints[m];
            // The edge, where the coverage crosses one half, about 1.5 pixels wide.
            float e = clamp(1.0 - abs(cov - 0.5) / max(1.5 * fwidth(cov), 1e-3), 0.0, 1.0);
            if (e > edge) { edge = e; line = tints[m]; }
        }
        color.rgb = mix(mix(base * 0.2, base, lit) + tint, line, 0.85 * edge);
    }

    out_color = color;
}
