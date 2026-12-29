#pragma once

#include "kaos/reactor/effect_params.h"
#include "kaos/reactor/hud_text.h"

#include <QImage>
#include <QSize>
#include <QString>

#include <memory>

class QColor;
class QFontMetricsF;
class QPainter;

namespace kaos::reactor {

// What the HUD shows; the sliders (size, position, typing, flicker...) are in
// EffectParams.
struct HudSetup {
    bool    enabled{false};
    int     source{kHudSourceText};  // HudSource: where the typed text comes from
    QString text;            // kHudSourceText: typed out line by line
    int     seed{1};         // kHudSourceCode, kHudSourceGlyphs, kHudSourceFile: which passages, which script
    QString file_path;       // kHudSourceFile: the text file, as saved in the project
    QString file_text;       // kHudSourceFile: its contents, read when it is loaded
    int     file_revision{0};  // bumped each time a file is read
    bool    marks{true};     // "+" marks
    bool    frame{true};     // corner brackets
    bool    lines{true};     // rules beside and under the text
    bool    readouts{true};  // time code and live levels
    int     revision{0};     // bumped on every change, so the picture is redrawn
};

struct HudMusic {
    float levels[kSpectrumBands + 1]{};   // the bands, Lows to Highs, then Full
    float pulse{0.f};                     // the Pulse input's hit envelope
    int   count{0};                       // Count hits so far
};

// A heads-up display over the picture: monospace text that types itself out (the
// panel's text, kaos-reactor's own C++ source, a loaded text file, or an invented script),
// readouts of the time and the music, "+" marks, rules and frame corners, with
// flicker that the Pulse hits strengthen. Drawn with QPainter in Liberation Mono (bundled,
// SIL Open Font License). Everything follows from the song time, so the preview and
// exports agree.
class Hud {
public:
    // The HUD at `size` for song time `t`. Returns the cached picture while nothing
    // visible changed (it moves on 30 times a second).
    const QImage& render(QSize size, const HudSetup& setup, const EffectParams& p,
                         const HudMusic& music, double t);

private:
    // Code, a text file or glyphs, scrolling like a terminal: draws the last lines typed from
    // (x0, y) and returns the y of the line after them; *cursor_x, *cursor_y are
    // where the cursor goes.
    float draw_stream(QPainter& g, const QFontMetricsF& fm, const HudSetup& setup,
                      const EffectParams& p, const HudMusic& music, double t, float x0,
                      float y, float line_h, float W, float H, int glitch_tick,
                      bool glitching, const QColor& ink, const QColor& dim, float* cursor_x,
                      float* cursor_y);
    // How many characters of an endless stream are typed at song time t: the
    // typing speed, plus a burst on every Count hit that Music (hud_react) sets.
    static double StreamTyped(const EffectParams& p, const HudMusic& music, double t);

    static QString FontFamily();
    static float   Hash(int a, int b);

    QImage image_;
    QSize  size_{};
    int    revision_{-1};
    long   tick_{-1};
    QString params_key_;
    std::unique_ptr<HudCodeStream>  code_;
    std::unique_ptr<HudGlyphStream> glyphs_;
    std::unique_ptr<HudFileStream>  file_;
    int                             code_seed_{0};
    int                             glyph_seed_{0};
    int                             file_seed_{0};
    int                             file_revision_{-1};
};

} // namespace kaos::reactor
