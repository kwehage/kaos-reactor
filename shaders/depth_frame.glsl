// Where a position of the frame falls in the Model Depth map, which is framed like
// the picture. xf: the picture's aspect ratio, pan x, pan y and zoom; xf2: the main
// pass's cinematic zoom, pan x and pan y, and its viewport ratio. `frame` is set when
// uv is a position of the finished frame (after the cinematic move), so the move is
// undone first; in the main pass uv is already before it.
vec2 depth_frame_uv(vec2 uv, vec4 xf, vec4 xf2, bool frame) {
    if (frame) uv = (uv - 0.5) / xf2.x + 0.5 - xf2.yz;
    uv = (uv - 0.5) / xf.w + 0.5 - xf.yz;
    if (xf.x > xf2.w) {
        float f = xf2.w / xf.x;
        uv.x = (1.0 - f) * 0.5 + uv.x * f;
    } else {
        float f = xf.x / xf2.w;
        uv.y = (1.0 - f) * 0.5 + uv.y * f;
    }
    return uv;
}
