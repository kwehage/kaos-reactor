#version 450
// Billboard rendering for fluid mode 27 (oil-in-water tendrils).
// Two dye phases are kept visually distinct: each particle carries a phase ID
// (0 = colour_a, 1 = colour_b) in v_color.a.  Live colours come from the
// FluidBillboardUBO so UI colour sliders take effect without re-spawning.

layout(location = 0) in vec4  v_color;   // .rgb = spawned dye, .a = phase ID (0 or 1)
layout(location = 1) in vec2  v_uv;
layout(location = 2) in float v_stretch;

layout(location = 0) out vec4 out_color;

layout(std140, binding = 2) uniform FluidBillboardUBO {
    vec4 color_a;
    vec4 color_b;
} fb;

void main() {
    vec2  uv = v_uv * 2.0 - 1.0;
    float r2 = dot(uv, uv);
    if (r2 > 1.0) discard;
    // Gaussian falloff: dense blob interiors accumulate to full opacity;
    // thin tendrils and edges remain semi-transparent.
    float a = exp(-r2 * 3.0) * 0.010;
    // Use the live UBO colours instead of the baked particle colour.
    // v_color.a == 0 → phase A (colour_a blob), 1 → phase B (colour_b blob).
    vec3  dye = mix(fb.color_a.rgb, fb.color_b.rgb, v_color.a);
    // Scale dye down so the dense centre doesn't saturate to maximum brightness.
    // The alpha channel still accumulates to full opacity; only the colour is dimmed.
    dye *= 0.55;
    out_color = vec4(dye * a, a);  // premultiplied for One/OneMinusSrcAlpha blend
}
