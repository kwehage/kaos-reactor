#include "kaos/reactor/hud.h"

#include <QColor>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QStringList>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <vector>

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

    // Flicker: a few frames dim or drop out, more of them and harder on each hit.
    const float r       = Hash(int(tick), 11);
    const float flicker = std::clamp(p.hud_flicker, 0.f, 1.f) * (0.6f + 0.8f * react * music.pulse);
    float alpha = std::clamp(p.hud_opacity, 0.f, 1.f);
    if (r < 0.12f * flicker)       alpha *= 0.15f;
    else if (r < 0.45f * flicker)  alpha *= 0.65f + 0.3f * Hash(int(tick), 12);
    alpha *= 1.f + 0.35f * react * music.pulse;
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

    // Text, typed out: the panel's text as a block, then a pause, then again; or
    // code or glyphs without end, scrolling.
    QFont font(FontFamily());
    font.setPixelSize(std::max(6, int(std::lround(H * (0.011f + 0.022f * p.hud_size)))));
    font.setStyleHint(QFont::Monospace);
    g.setFont(font);
    const QFontMetricsF fm(font);
    const float line_h = float(fm.height()) * 1.25f;
    const float x0 = std::clamp(p.hud_x, 0.f, 1.f) * W;
    float       y  = std::clamp(p.hud_y, 0.f, 1.f) * H;

    // A hit shoves a few lines sideways for a moment.
    const int   glitch_tick = int(tick / 3);
    const bool  glitching   = react > 0.f && music.pulse > 0.75f && Hash(glitch_tick, 5) < react;

    const float block_top = y - float(fm.ascent());
    float cursor_x = x0, cursor_y = y;
    bool  show_cursor = std::fmod(t * 2.0, 1.0) < 0.5;
    bool  typed_any   = true;
    if (setup.source == kHudSourceCode || setup.source == kHudSourceGlyphs ||
        setup.source == kHudSourceFile) {
        y = draw_stream(g, fm, setup, p, music, t, x0, y, line_h, W, H, glitch_tick, glitching,
                        ink, dim, &cursor_x, &cursor_y);
    } else {
        const QStringList lines = setup.text.split('\n');
        int total = 0;
        for (const QString& l : lines) total += int(l.size()) + 1;
        const double cps    = 4.0 + 60.0 * double(std::clamp(p.hud_typing, 0.f, 1.f));
        const double period = total / cps + 4.0;
        const int    typed  = std::min(total, int(std::fmod(std::max(0.0, t), period) * cps));
        int shown = 0;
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
        show_cursor = show_cursor && typed < total;
        typed_any   = typed > 0;
    }
    if (show_cursor)
        g.fillRect(QRectF(cursor_x + 1.f, cursor_y - float(fm.ascent()) * 0.85f,
                          float(fm.horizontalAdvance('M')) * 0.6f, float(fm.ascent())), ink);
    const float block_bottom = y - line_h + float(fm.descent());

    // Rules beside and under the text.
    if (setup.lines && typed_any) {
        g.setPen(QPen(dim, stroke));
        const float lx = x0 - float(fm.horizontalAdvance('M')) * 0.8f;
        g.drawLine(QPointF(lx, block_top), QPointF(lx, block_bottom));
        const float uw = W * 0.18f;
        g.drawLine(QPointF(x0, block_bottom + line_h * 0.5f),
                   QPointF(x0 + uw, block_bottom + line_h * 0.5f));
    }

    // Readouts: time code, the band levels as bars, the hit count.
    if (setup.readouts) {
        const double ts = std::max(0.0, t);
        const int    mm = int(ts / 60.0), ss = int(std::fmod(ts, 60.0)), ff = int(std::fmod(ts, 1.0) * 30.0);
        float ry = block_bottom + line_h * (setup.lines ? 1.6f : 1.0f) + float(fm.ascent());
        g.setPen(ink);
        g.drawText(QPointF(x0, ry), QString::asprintf("T   %02d:%02d:%02d", mm, ss, ff));
        ry += line_h;
        const float cell = float(fm.horizontalAdvance('M'));
        for (int b = 0; b <= kSpectrumBands; ++b) {
            const float v = std::clamp(music.levels[b], 0.f, 1.f);
            g.setPen(ink);
            g.drawText(QPointF(x0, ry), QString::asprintf("%s %.2f", AudioSourceMeter(b), double(v)));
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
        g.drawText(QPointF(x0, ry), QString::asprintf("HITS %04d", music.count));
    }
    return image_;
}

// ── Code and glyph streams ───────────────────────────────────────────────────

double Hud::StreamTyped(const EffectParams& p, const HudMusic& music, double t) {
    const double cps   = 4.0 + 60.0 * double(std::clamp(p.hud_typing, 0.f, 1.f));
    const double burst = 60.0 * double(std::clamp(p.hud_react, 0.f, 1.f));
    // Each hit types `burst` characters more, quickly at first: (count - envelope)
    // climbs by one over the hit as its envelope falls from 1 to 0.
    const double hits = std::max(0.0, double(music.count) -
                                          double(std::clamp(music.pulse, 0.f, 1.f)));
    return cps * std::max(0.0, t) + burst * hits;
}

// Simple C++ colouring for the code stream: what each character is.
enum CodeKind { kCodePlain = 0, kCodeKeyword, kCodeLiteral, kCodeComment };

static std::vector<unsigned char> CodeKinds(const QString& l) {
    static const char* const kKeywords[] = {
        "alignas", "auto", "bool", "break", "case", "catch", "char", "class", "const",
        "constexpr", "continue", "default", "delete", "do", "double", "else", "enum",
        "explicit", "false", "float", "for", "friend", "if", "inline", "int", "long",
        "namespace", "new", "noexcept", "nullptr", "operator", "override", "private",
        "protected", "public", "return", "short", "signed", "size_t", "sizeof", "static",
        "static_cast", "struct", "switch", "template", "this", "throw", "true", "try",
        "typename", "uint32_t", "uint64_t", "int64_t", "unsigned", "virtual", "void",
        "volatile", "while"};
    std::vector<unsigned char> kind(size_t(l.size()), kCodePlain);
    if (l.trimmed().startsWith('#')) {
        std::fill(kind.begin(), kind.end(), kCodeComment);
        return kind;
    }
    const int n = int(l.size());
    int i = 0;
    while (i < n) {
        const QChar c = l[i];
        if (c == '/' && i + 1 < n && (l[i + 1] == '/' || l[i + 1] == '*')) {
            std::fill(kind.begin() + i, kind.end(), kCodeComment);
            break;
        }
        int j = i + 1;
        unsigned char k = kCodePlain;
        if (c == '"' || c == '\'') {
            while (j < n && l[j] != c) j += l[j] == '\\' ? 2 : 1;
            j = std::min(n, j + 1);
            k = kCodeLiteral;
        } else if (c.isDigit()) {
            while (j < n && (l[j].isLetterOrNumber() || l[j] == '.' || l[j] == '\'')) ++j;
            k = kCodeLiteral;
        } else if (c.isLetter() || c == '_') {
            while (j < n && (l[j].isLetterOrNumber() || l[j] == '_')) ++j;
            const QStringView word = QStringView(l).mid(i, j - i);
            for (const char* kw : kKeywords)
                if (word == QLatin1String(kw)) { k = kCodeKeyword; break; }
        }
        std::fill(kind.begin() + i, kind.begin() + j, k);
        i = j;
    }
    return kind;
}

float Hud::draw_stream(QPainter& g, const QFontMetricsF& fm, const HudSetup& setup,
                       const EffectParams& p, const HudMusic& music, double t, float x0,
                       float y, float line_h, float W, float H, int glitch_tick,
                       bool glitching, const QColor& ink, const QColor& dim, float* cursor_x,
                       float* cursor_y) {
    const bool code = setup.source == kHudSourceCode;
    const bool file = setup.source == kHudSourceFile;
    HudLineStream* stream = nullptr;
    if (file) {
        if (!file_ || file_seed_ != setup.seed || file_revision_ != setup.file_revision) {
            file_          = std::make_unique<HudFileStream>(setup.file_text, setup.seed);
            file_seed_     = setup.seed;
            file_revision_ = setup.file_revision;
        }
        stream = file_.get();
    } else if (code) {
        if (!code_ || code_seed_ != setup.seed) {
            code_      = std::make_unique<HudCodeStream>(setup.seed);
            code_seed_ = setup.seed;
        }
        stream = code_.get();
    } else {
        if (!glyphs_ || glyph_seed_ != setup.seed) {
            glyphs_     = std::make_unique<HudGlyphStream>(setup.seed);
            glyph_seed_ = setup.seed;
        }
        stream = glyphs_.get();
    }
    int last = 0, column = 0;
    stream->locate(int64_t(StreamTyped(p, music, t)), &last, &column);
    // As many lines as fit above the bottom fifth of the frame, up to 14 of code or
    // text or 9 of glyphs, the newest at the bottom.
    const int   fit   = int((H * 0.8f - y) / line_h) + 1;
    const int   rows  = std::clamp(fit, 3, code || file ? 14 : 9);
    const int   first = std::max(0, last - rows + 1);
    const float adv   = float(fm.horizontalAdvance('M'));
    const float right = W * 0.97f;
    *cursor_x = x0;
    *cursor_y = y;

    // Glyphs stand as tall as the font's capitals, drawn at one stroke weight.
    const float gh = float(fm.capHeight());
    const QPen  glyph_pen(ink, std::max(1.f, gh * 0.11f), Qt::SolidLine, Qt::RoundCap,
                          Qt::RoundJoin);
    // Code: keywords at full strength, names a little dimmer, literals a cool tint,
    // comments, preprocessor lines and the file headers dim.
    QColor plain = ink;
    plain.setAlpha(int(std::lround(ink.alpha() * 0.82)));
    const QColor literal(196, 226, 236, ink.alpha());

    for (int li = first; li <= last; ++li) {
        const int n = li < last ? stream->length(li) : std::min(column, stream->length(li));
        float dx = 0.f;
        if (glitching && Hash(glitch_tick * 31 + li, 7) < 0.3f)
            dx = (Hash(glitch_tick, li) - 0.5f) * H * 0.04f;
        float x = x0 + dx;
        if (file) {
            const int shown = std::clamp(int((right - x) / adv), 0, n);
            g.setPen(plain);
            g.drawText(QPointF(x, y), file_->line(li).left(shown));
            x += float(shown) * adv;
        } else if (code) {
            const QString& l      = code_->line(li);
            const bool     header = code_->is_header(li);
            const int      shown  = std::clamp(int((right - x) / adv), 0, n);
            const std::vector<unsigned char> kinds = CodeKinds(l);
            for (int i = 0; i < shown;) {
                int j = i + 1;
                while (j < shown && kinds[size_t(j)] == kinds[size_t(i)]) ++j;
                const int k = header ? int(kCodeComment) : int(kinds[size_t(i)]);
                g.setPen(k == kCodeKeyword   ? ink
                         : k == kCodeLiteral ? literal
                         : k == kCodeComment ? dim
                                             : plain);
                g.drawText(QPointF(x + float(i) * adv, y), l.mid(i, j - i));
                i = j;
            }
            x += float(shown) * adv;
        } else {
            const std::vector<int>& l = glyphs_->line(li);
            for (int i = 0; i < n && i < int(l.size()); ++i) {
                const int gi = l[size_t(i)];
                if (gi < 0) {
                    x += gh * 0.9f;   // a word gap
                    continue;
                }
                const float w = glyphs_->width(gi) * gh;
                if (x + w > right) break;
                const QTransform xf(gh, 0.0, 0.0, gh, x, y);
                g.strokePath(xf.map(glyphs_->glyph(gi)), glyph_pen);
                x += w + gh * 0.45f;
            }
        }
        *cursor_x = x;
        *cursor_y = y;
        y += line_h;
    }
    return y;
}

} // namespace kaos::reactor
