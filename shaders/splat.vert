#version 450
// One screen-space ellipse per Gaussian, drawn back to front in sorted order.
layout(std430, binding = 0) readonly buffer Proj  { uvec4 projected[]; };
layout(std430, binding = 1) readonly buffer Order { uint  order[]; };

layout(location = 0) out vec4 v_color;
layout(location = 1) out vec2 v_uv;   // position in standard deviations

void main() {
    uint  id = order[gl_InstanceIndex];
    uvec4 a  = projected[2u * id];
    uvec4 b  = projected[2u * id + 1u];
    vec4 col = vec4(unpackHalf2x16(b.y), unpackHalf2x16(b.z));
    if (col.a <= 0.0) {   // culled: all corners on one point outside the view
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        v_color = vec4(0.0);
        v_uv = vec2(0.0);
        return;
    }
    vec2 corner = vec2(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1)) * 2.0 - 1.0;
    vec2 center = uintBitsToFloat(a.xy);
    vec2 ax1 = unpackHalf2x16(a.w);
    vec2 ax2 = unpackHalf2x16(b.x);
    gl_Position = vec4(center + corner.x * ax1 + corner.y * ax2, uintBitsToFloat(a.z), 1.0);
    v_uv    = corner * uintBitsToFloat(b.w);
    v_color = col;
}
