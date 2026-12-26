#include "kaos/reactor/hud.h"

#include <QFontDatabase>
#include <QPainter>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

static constexpr double kHudRate = 30.0;   // redraws per second at most

QString Hud::FontFamily() {
    static const QString family = [] {
        const int id = QFontDatabase::addApplicationFont(":/fonts/LiberationMono-Regular.ttf");
        const QStringList families = id >= 0 ? QFontDatabase::applicationFontFamilies(id)
                                             : QStringList{};
        return families.isEmpty() ? QStringLiteral("monospace") : families.front();
    }();
    return family;
}

float Hud::Hash(int a, int b) {
    unsigned x = unsigned(a) * 0x9e3779b1u ^ unsigned(b) * 0x85ebca77u;
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return float(x & 0xffffffu) / 16777215.f;
}

const QImage& Hud::render(QSize size, const HudSetup& setup, const EffectParams& p,
                          const HudMusic& music, double t) {
    const long tick = long(std::floor(std::max(0.0, t) * kHudRate));
    const QString key = QString::asprintf("%.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f",
                                          p.hud_opacity, p.hud_size, p.hud_x, p.hud_y,
                                          p.hud_typing, p.hud_flicker, p.hud_react, p.hud_grid);
    if (size == size_ && setup.revision == revision_ && tick == tick_ && key == params_key_)
        return image_;
    size_       = size;
    revision_   = setup.revision;
    tick_       = tick;
    params_key_ = key;
    if (image_.size() != size) image_ = QImage(size, QImage::Format_RGBA8888_Premultiplied);
    image_.fill(Qt::transparent);
    if (!setup.enabled || size.isEmpty()) return image_;

    const float W = float(size.width()), H = float(size.height());
    const float react = std::clamp(p.hud_react, 0.f, 1.f);

    // Flicker: a few frames dim or drop out, more of them and harder on the beat.
    const float r       = Hash(int(tick), 11);
    const float flicker = std::clamp(p.hud_flicker, 0.f, 1.f) * (0.6f + 0.8f * react * music.beat);
    float alpha = std::clamp(p.hud_opacity, 0.f, 1.f);
    if (r < 0.12f * flicker)       alpha *= 0.15f;
    else if (r < 0.45f * flicker)  alpha *= 0.65f + 0.3f * Hash(int(tick), 12);
    alpha *= 1.f + 0.35f * react * music.beat;
    alpha  = std::clamp(alpha, 0.f, 1.f);
    if (alpha <= 0.002f) return image_;

    QPainter g(&image_);
    g.setRenderHint(QPainter::Antialiasing, true);
    g.setRenderHint(QPainter::TextAntialiasing, true);
    const QColor ink(236, 240, 236, int(std::lround(alpha * 255.f)));
    const QColor dim(236, 240, 236, int(std::lround(alpha * 120.f)));
    const float  stroke = std::max(1.f, H / 900.f);

    // "+" marks: the four corners, or a grid of them.
    if (setup.marks) {
        g.setPen(QPen(ink, stroke));
        const float arm   = H * 0.009f;
        const float inset = H * 0.07f;
        const int   cols  = p.hud_grid > 0.01f ? 2 + int(std::lround(p.hud_grid * 10.f)) : 2;
        const int   rows  = p.hud_grid > 0.01f ? 2 + int(std::lround(p.hud_grid * 6.f)) : 2;
        for (int i = 0; i < cols; ++i)
            for (int j = 0; j < rows; ++j) {
                const float x = inset * W / H + (W - 2.f * inset * W / H) * float(i) / float(cols - 1);
                const float y = inset + (H - 2.f * inset) * float(j) / float(rows - 1);
                g.drawLine(QPointF(x - arm, y), QPointF(x + arm, y));
                g.drawLine(QPointF(x, y - arm), QPointF(x, y + arm));
            }
    }

    // Frame corners.
    if (setup.frame) {
        g.setPen(QPen(dim, stroke));
        const float m = H * 0.035f, len = H * 0.05f;
        const QPointF c[4] = {{m, m}, {W - m, m}, {m, H - m}, {W - m, H - m}};
        for (int k = 0; k < 4; ++k) {
            const float sx = k % 2 ? -1.f : 1.f, sy = k / 2 ? -1.f : 1.f;
            g.drawLine(c[k], c[k] + QPointF(sx * len, 0.f));
            g.drawLine(c[k], c[k] + QPointF(0.f, sy * len));
        }
    }

    // Text, typed out: the whole block, then a pause, then again.
    QFont font(FontFamily());
    font.setPixelSize(std::max(6, int(std::lround(H * (0.011f + 0.022f * p.hud_size)))));
    font.setStyleHint(QFont::Monospace);
    g.setFont(font);
    const QFontMetricsF fm(font);
    const float line_h = float(fm.height()) * 1.25f;
    const float x0 = std::clamp(p.hud_x, 0.f, 1.f) * W;
    float       y  = std::clamp(p.hud_y, 0.f, 1.f) * H;

    const QStringList lines = setup.text.split('\n');
    int total = 0;
    for (const QString& l : lines) total += int(l.size()) + 1;
    const double cps    = 4.0 + 60.0 * double(std::clamp(p.hud_typing, 0.f, 1.f));
    const double period = total / cps + 4.0;
    const int    typed  = std::min(total, int(std::fmod(std::max(0.0, t), period) * cps));
    const bool   cursor = std::fmod(t * 2.0, 1.0) < 0.5;

    // A hit shoves a few lines sideways for a moment.
    const int   glitch_tick = int(tick / 3);
    const bool  glitching   = react > 0.f && music.beat > 0.75f && Hash(glitch_tick, 5) < react;

    float block_top = y - float(fm.ascent());
    int   shown = 0;
    float cursor_x = x0, cursor_y = y;
    for (int li = 0; li < lines.size(); ++li) {
        const QString& l = lines[li];
        if (shown >= typed) break;
        const int n = std::min(int(l.size()), typed - shown);
        float dx = 0.f;
        if (glitching && Hash(glitch_tick * 31 + li, 7) < 0.3f)
            dx = (Hash(glitch_tick, li) - 0.5f) * H * 0.04f;
        g.setPen(ink);
        g.drawText(QPointF(x0 + dx, y), l.left(n));
        cursor_x = x0 + dx + float(fm.horizontalAdvance(l.left(n)));
        cursor_y = y;
        shown += int(l.size()) + 1;
        y += line_h;
    }
    if (cursor && typed < total)
        g.fillRect(QRectF(cursor_x + 1.f, cursor_y - float(fm.ascent()) * 0.85f,
                          float(fm.horizontalAdvance('M')) * 0.6f, float(fm.ascent())), ink);
    const float block_bottom = y - line_h + float(fm.descent());

    // Rules beside and under the text.
    if (setup.lines && typed > 0) {
        g.setPen(QPen(dim, stroke));
        const float lx = x0 - float(fm.horizontalAdvance('M')) * 0.8f;
        g.drawLine(QPointF(lx, block_top), QPointF(lx, block_bottom));
        const float uw = W * 0.18f;
        g.drawLine(QPointF(x0, block_bottom + line_h * 0.5f),
                   QPointF(x0 + uw, block_bottom + line_h * 0.5f));
    }

    // Readouts: time code, levels as bars, the beat count.
    if (setup.readouts) {
        const double ts = std::max(0.0, t);
        const int    mm = int(ts / 60.0), ss = int(std::fmod(ts, 60.0)), ff = int(std::fmod(ts, 1.0) * 30.0);
        float ry = block_bottom + line_h * (setup.lines ? 1.6f : 1.0f) + float(fm.ascent());
        g.setPen(ink);
        g.drawText(QPointF(x0, ry), QString::asprintf("T   %02d:%02d:%02d", mm, ss, ff));
        ry += line_h;
        const struct { const char* name; float v; } levels[] = {
            {"RMS ", music.rms}, {"LOW ", music.bass}, {"MID ", music.mid}, {"HIGH", music.treble}};
        const float cell = float(fm.horizontalAdvance('M'));
        for (const auto& lv : levels) {
            const float v = std::clamp(lv.v, 0.f, 1.f);
            g.setPen(ink);
            g.drawText(QPointF(x0, ry), QString::asprintf("%s %.2f", lv.name, double(v)));
            const float bx = x0 + cell * 10.f;
            for (int k = 0; k < 12; ++k) {
                const QRectF rc(bx + float(k) * cell * 0.7f, ry - float(fm.ascent()) * 0.7f,
                                cell * 0.5f, float(fm.ascent()) * 0.6f);
                if (float(k) < v * 12.f) g.fillRect(rc, ink);
                else { g.setPen(QPen(dim, stroke)); g.drawRect(rc); }
            }
            ry += line_h;
        }
        g.setPen(ink);
        g.drawText(QPointF(x0, ry), QString::asprintf("BEAT %04d", music.beat_count));
    }
    return image_;
}

} // namespace kaos::reactor
