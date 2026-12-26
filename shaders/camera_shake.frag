#version 450
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;

const int POINTS = 128;

layout(std140, binding = 0) uniform Shake {
    vec4 rect;                 // the picture within the texture
    vec4 timing;               // path points per frame height, per exposure, taps, y_up
    vec4 path[POINTS / 2];     // uv offsets (y down), two points per vec4
} s;
layout(binding = 1) uniform sampler2D u_scene;
layout(binding = 2) uniform sampler2D u_bg;

vec2 point(int i) {
    vec4 v = s.path[i / 2];
    return i % 2 == 0 ? v.xy : v.zw;
}

vec2 path_at(float p) {
    p = clamp(p, 0.0, float(POINTS - 1));
    int i = min(int(p), POINTS - 2);
    return mix(point(i), point(i + 1), p - float(i));
}

vec3 tap(vec2 uv) {
    uv = 1.0 - abs(1.0 - abs(uv));   // mirror past the edges so no border shows
    vec2 px = 0.5 / vec2(textureSize(u_scene, 0));
    vec2 at = clamp(s.rect.xy + uv * s.rect.zw, s.rect.xy + px, s.rect.xy + s.rect.zw - px);
    vec4 c  = texture(u_scene, at);
    return mix(texture(u_bg, at).rgb, c.rgb, c.a);
}

void main() {
    bool  y_up  = s.timing.w > 0.5;
    float row   = (y_up ? 1.0 - frag_uv.y : frag_uv.y) * s.timing.x;
    int   taps  = int(s.timing.z);

    // Averaged as light rather than as pixel values, so small lamps leave bright streaks.
    vec3 sum = vec3(0.0);
    for (int i = 0; i < taps; i++) {
        vec2 o = path_at(row + s.timing.y * (float(i) + 0.5) / float(taps));
        if (y_up) o.y = -o.y;
        vec3 c = tap(frag_uv - o);
        sum += c * c;
    }
    out_color = vec4(sqrt(sum / float(taps)), 1.0);
}
