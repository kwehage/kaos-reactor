#pragma once

class QRhiTexture;

namespace kaos::reactor {

// The Model Depth map for a stage effect that reads it (Pixel Sort's Depth key,
// Slit-Scan's Depth delay): the texture and how it is framed (depth_frame.glsl).
struct DepthInput {
    QRhiTexture* map{nullptr};   // always valid while rendering (a 1x1 stand-in without one)
    bool         present{false};
    float        xf[4]{};        // the picture's aspect ratio, pan x, pan y, zoom
    float        xf2[4]{};       // the main pass's cinematic zoom, pan x, pan y; viewport ratio
};

} // namespace kaos::reactor
