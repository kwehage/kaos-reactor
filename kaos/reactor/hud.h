#pragma once

#include "kaos/reactor/effect_params.h"

#include <QImage>
#include <QSize>
#include <QString>

namespace kaos::reactor {

// What the HUD shows; the sliders (size, position, typing, flicker...) are in
// EffectParams.
struct HudSetup {
    bool    enabled{false};
    QString text;            // typed out line by line
    bool    marks{true};     // "+" marks
    bool    frame{true};     // corner brackets
    bool    lines{true};     // rules beside and under the text
    bool    readouts{true};  // time code and live levels
    int     revision{0};     // bumped on every change, so the picture is redrawn
};

struct HudMusic {
    float rms{0.f}, bass{0.f}, mid{0.f}, treble{0.f}, beat{0.f};
    int   beat_count{0};
};

// A heads-up display over the picture: monospace text that types itself out,
// readouts of the time and the music, "+" marks, rules and frame corners, with
// flicker that the beats strengthen. Drawn with QPainter in Liberation Mono (bundled,
// SIL Open Font License). Everything follows from the song time, so the preview and
// exports agree.
class Hud {
public:
    // The HUD at `size` for song time `t`. Returns the cached picture while nothing
    // visible changed (it moves on 30 times a second).
    const QImage& render(QSize size, const HudSetup& setup, const EffectParams& p,
                         const HudMusic& music, double t);

private:
    static QString FontFamily();
    static float   Hash(int a, int b);

    QImage image_;
    QSize  size_{};
    int    revision_{-1};
    long   tick_{-1};
    QString params_key_;
};

} // namespace kaos::reactor
