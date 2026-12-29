#include "kaos/reactor/hud_text.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

namespace kaos::reactor {

// ── Random numbers ───────────────────────────────────────────────────────────

uint64_t HudRandom::next() {
    uint64_t z = (state_ += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

double HudRandom::uniform() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }

int HudRandom::below(int n) { return n <= 1 ? 0 : int(next() % uint64_t(n)); }

int HudRandom::zipf(int n, double exponent) {
    double total = 0.0;
    for (int i = 0; i < n; ++i) total += 1.0 / std::pow(double(i + 1), exponent);
    double u = uniform() * total;
    for (int i = 0; i < n; ++i) {
        u -= 1.0 / std::pow(double(i + 1), exponent);
        if (u <= 0.0) return i;
    }
    return n - 1;
}

uint64_t HudRandom::Mix(uint64_t a, uint64_t b) {
    HudRandom r(a * 0x9e3779b97f4a7c15ull ^ (b + 0x632be59bd9b4e019ull));
    return r.next();
}

// ── Line streams ─────────────────────────────────────────────────────────────

void HudLineStream::ensure(int64_t n) {
    while (end_.empty() || end_.back() <= n) append_lines();
}

void HudLineStream::ensure_line(int i) {
    while (int(end_.size()) <= i) append_lines();
}

void HudLineStream::locate(int64_t n, int* line, int* column) {
    n = std::max<int64_t>(0, n);
    ensure(n);
    const auto it = std::upper_bound(end_.begin(), end_.end(), n);
    *line = int(it - end_.begin());
    const int64_t start = *line > 0 ? end_[size_t(*line - 1)] : 0;
    *column = int(n - start);
}

int HudLineStream::length(int i) {
    ensure_line(i);
    const int64_t start = i > 0 ? end_[size_t(i - 1)] : 0;
    return int(end_[size_t(i)] - start) - 1;
}

// ── C++ source ───────────────────────────────────────────────────────────────

const std::vector<HudCodeStream::File>& HudCodeStream::Files() {
    static const std::vector<File> files = [] {
        std::vector<File> out;
        const QString root = QStringLiteral(":/kaos_sources/");
        QDirIterator it(root, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) continue;
            QString text = QString::fromUtf8(f.readAll());
            text.replace(QLatin1Char('\t'), QStringLiteral("    "));
            text.remove(QLatin1Char('\r'));
            File file;
            file.path  = path.mid(root.size());
            file.lines = text.split(QLatin1Char('\n'));
            while (!file.lines.isEmpty() && file.lines.back().trimmed().isEmpty())
                file.lines.removeLast();
            if (file.lines.size() >= 8) out.push_back(std::move(file));
        }
        // The resource order is not guaranteed: sorted, a seed means the same text.
        std::sort(out.begin(), out.end(),
                  [](const File& a, const File& b) { return a.path < b.path; });
        return out;
    }();
    return files;
}

HudCodeStream::HudCodeStream(int seed) : rng_(HudRandom::Mix(uint64_t(uint32_t(seed)), 0xc0de)) {}

void HudCodeStream::append_lines() {
    const std::vector<File>& files = Files();
    const auto push = [this](const QString& l, bool header) {
        lines_.push_back(l);
        header_.push_back(header);
        end_.push_back((end_.empty() ? 0 : end_.back()) + l.size() + 1);
    };
    if (files.empty()) {
        push(QStringLiteral("// (no source embedded)"), true);
        return;
    }
    // Files by the square root of their length: the big ones more often, the short
    // headers now and then.
    double total_weight = 0.0;
    for (const File& x : files) total_weight += std::sqrt(double(x.lines.size()));
    double pick = rng_.uniform() * total_weight;
    size_t fi = 0;
    while (fi + 1 < files.size() && (pick -= std::sqrt(double(files[fi].lines.size()))) > 0.0) ++fi;
    const File& f = files[fi];
    const int   total = int(f.lines.size());
    const int   n     = std::min(total, 18 + rng_.below(43));
    // Start at the top of a block: just after a blank line, if one is near.
    int start = rng_.below(std::max(1, total - n + 1));
    for (int k = 0; k < 12 && start > 0; ++k, --start)
        if (f.lines[start - 1].trimmed().isEmpty()) break;
    if (chunk_ > 0) push(QString(), false);
    push(QStringLiteral("// -- %1:%2").arg(f.path).arg(start + 1), true);
    for (int i = start; i < std::min(total, start + n); ++i) push(f.lines[i], false);
    ++chunk_;
}

const QString& HudCodeStream::line(int i) {
    ensure_line(i);
    return lines_[size_t(i)];
}

bool HudCodeStream::is_header(int i) {
    ensure_line(i);
    return header_[size_t(i)];
}

// ── Text file ────────────────────────────────────────────────────────────────

HudFileStream::HudFileStream(const QString& text, int seed)
    : rng_(HudRandom::Mix(uint64_t(uint32_t(seed)), 0xf11e)) {
    QString t = text;
    t.remove(QLatin1Char('\r'));
    t.replace(QLatin1Char('\t'), QStringLiteral("    "));
    for (const QString& raw : t.split(QLatin1Char('\n'))) {
        QString l = raw;
        while (!l.isEmpty() && l.back().isSpace()) l.chop(1);
        // Wrap at the last space before the column limit, or hard at the limit.
        while (l.size() > kWrap) {
            int cut = int(l.lastIndexOf(QLatin1Char(' '), kWrap));
            if (cut <= 0) cut = kWrap;
            source_.append(l.left(cut));
            l = l.mid(cut);
            while (!l.isEmpty() && l.front() == QLatin1Char(' ')) l.remove(0, 1);
        }
        source_.append(l);
    }
    while (!source_.isEmpty() && source_.back().isEmpty()) source_.removeLast();
    while (!source_.isEmpty() && source_.front().isEmpty()) source_.removeFirst();
}

void HudFileStream::append_lines() {
    const auto push = [this](const QString& l) {
        lines_.push_back(l);
        end_.push_back((end_.empty() ? 0 : end_.back()) + l.size() + 1);
    };
    if (source_.isEmpty()) {
        push(QStringLiteral("(no text file loaded)"));
        return;
    }
    const int total = int(source_.size());
    const int n     = std::min(total, 4 + rng_.below(21));
    // Start at the top of a paragraph: just after a blank line, if one is near.
    int start = rng_.below(std::max(1, total - n + 1));
    for (int k = 0; k < 12 && start > 0; ++k, --start)
        if (source_[start - 1].trimmed().isEmpty()) break;
    while (start < total - 1 && source_[start].trimmed().isEmpty()) ++start;
    if (chunk_ > 0) push(QString());
    // A run of blank lines inside the passage is shown as one.
    bool blank = false;
    for (int i = start; i < std::min(total, start + n); ++i) {
        const bool b = source_[i].trimmed().isEmpty();
        if (b && blank) continue;
        blank = b;
        push(source_[i]);
    }
    ++chunk_;
}

const QString& HudFileStream::line(int i) {
    ensure_line(i);
    return lines_[size_t(i)];
}

// ── Invented script ──────────────────────────────────────────────────────────

HudGlyphStream::HudGlyphStream(int seed)
    : seed_(HudRandom::Mix(uint64_t(uint32_t(seed)), 0x91f)) {
    HudRandom rng(seed_);
    make_alphabet(rng);
    make_lexicon(rng);
}

// The glyphs are drawn on a grid of 3 columns by 5 rows of nodes, y 0 at the
// baseline and -1 at the top. The alphabet shares a style: how often it uses arcs
// and diagonals, whether a bar runs along the top of most glyphs, how often a stem
// drops below the baseline and how often a dot sits above or below. A glyph is two
// to four strokes, at least one of them on the baseline, and no two are the same.
void HudGlyphStream::make_alphabet(HudRandom& rng) {
    const double p_arc      = 0.15 + 0.35 * rng.uniform();
    const double p_diagonal = 0.10 + 0.35 * rng.uniform();
    const bool   headline   = rng.uniform() < 0.35;
    const double p_descend  = 0.05 + 0.15 * rng.uniform();
    const double p_dot      = 0.10 + 0.20 * rng.uniform();
    const int    count      = 40 + rng.below(41);
    const auto   row_y      = [](int row) { return -float(row) / 4.f; };  // 0 baseline, 4 top

    std::set<QString> seen;
    for (int tries = 0; int(glyphs_.size()) < count && tries < count * 50; ++tries) {
        const int   wi = rng.below(3);
        const float w  = 0.6f + 0.2f * float(wi);
        const float xs[3] = {0.f, w * 0.5f, w};
        QPainterPath path;
        QString      sig = QString::number(wi);
        bool on_baseline = false;
        const int strokes = 2 + rng.below(3);
        for (int s = 0; s < strokes; ++s) {
            const double u = rng.uniform();
            if (u < p_arc) {
                // A quarter or half arc in the upper or lower half, or over the whole height.
                const bool  full  = rng.below(4) == 0;
                const float top   = full ? -1.f : (rng.below(2) ? -1.f : -0.5f);
                const float h     = full ? 1.f : 0.5f;
                const QRectF box(0.f, top, w, h);
                const int   start = 90 * rng.below(4);
                const int   span  = rng.below(2) ? 180 : 90;
                path.arcMoveTo(box, start);
                path.arcTo(box, start, span);
                on_baseline = on_baseline || top + h >= -0.001f;
                sig += QString(" a%1%2%3%4").arg(full).arg(top).arg(start).arg(span);
            } else if (u < p_arc + p_diagonal) {
                const int c0 = rng.below(3), r0 = rng.below(5);
                int       c1 = rng.below(3), r1 = rng.below(5);
                if (c1 == c0) c1 = (c0 + 1 + rng.below(2)) % 3;
                if (std::abs(r1 - r0) < 2) r1 = r0 >= 2 ? r0 - 2 : r0 + 2;
                path.moveTo(xs[c0], row_y(r0));
                path.lineTo(xs[c1], row_y(r1));
                on_baseline = on_baseline || r0 == 0 || r1 == 0;
                sig += QString(" d%1%2%3%4").arg(c0).arg(r0).arg(c1).arg(r1);
            } else if (u < 0.5 + 0.5 * (p_arc + p_diagonal)) {
                // A stem, sometimes dropping below the baseline.
                const int c  = rng.below(3);
                const int r1 = 2 + rng.below(3);
                int       r0 = rng.below(3);
                if (r1 - r0 < 2) r0 = std::max(0, r1 - 2);
                const bool  descend = r0 == 0 && rng.uniform() < p_descend;
                path.moveTo(xs[c], descend ? 0.3f : row_y(r0));
                path.lineTo(xs[c], row_y(r1));
                on_baseline = on_baseline || r0 == 0;
                sig += QString(" s%1%2%3%4").arg(c).arg(r0).arg(r1).arg(descend);
            } else {
                const int r  = rng.below(5);
                const int c0 = rng.below(2);
                const int c1 = c0 == 0 ? 1 + rng.below(2) : 2;
                path.moveTo(xs[c0], row_y(r));
                path.lineTo(xs[c1], row_y(r));
                on_baseline = on_baseline || r == 0;
                sig += QString(" b%1%2%3").arg(r).arg(c0).arg(c1);
            }
        }
        if (headline && rng.uniform() < 0.8) {
            path.moveTo(0.f, -1.f);
            path.lineTo(w, -1.f);
            sig += QStringLiteral(" H");
        }
        if (rng.uniform() < p_dot) {
            const int   c = rng.below(3);
            const bool  above = rng.below(2) != 0;
            path.addEllipse(QPointF(xs[c], above ? -1.3f : 0.3f), 0.05, 0.05);
            sig += QString(" o%1%2").arg(c).arg(above);
        }
        if (!on_baseline) {
            path.moveTo(0.f, 0.f);
            path.lineTo(w, 0.f);
            sig += QStringLiteral(" B");
        }
        if (!seen.insert(sig).second) continue;
        glyphs_.push_back(path);
        widths_.push_back(w);
    }
    // The sentence mark: a short tick on the baseline.
    QPainterPath mark;
    mark.moveTo(0.f, 0.f);
    mark.lineTo(0.f, -0.35f);
    glyphs_.push_back(mark);
    widths_.push_back(0.f);
}

// Word lengths peak at three to five glyphs; the glyphs and the words both follow
// a Zipf-like distribution, so some glyphs and some words keep coming back.
void HudGlyphStream::make_lexicon(HudRandom& rng) {
    static const int kLengths[] = {1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 6, 6, 7, 8};
    const int n = alphabet_size();
    std::vector<int> order(static_cast<size_t>(n));   // glyph popularity: a seeded order of the alphabet
    for (int i = 0; i < n; ++i) order[size_t(i)] = i;
    for (int i = n - 1; i > 0; --i) std::swap(order[size_t(i)], order[size_t(rng.below(i + 1))]);
    std::set<std::vector<int>> seen;
    for (int tries = 0; lexicon_.size() < 320 && tries < 20000; ++tries) {
        const int len = kLengths[rng.below(int(std::size(kLengths)))];
        std::vector<int> word;
        for (int k = 0; k < len; ++k) word.push_back(order[size_t(rng.zipf(n, 0.9))]);
        if (seen.insert(word).second) lexicon_.push_back(word);
    }
}

// Paragraphs of three to eight lines with a blank line between them, the last line
// often short; sentences of four to ten words end in the sentence mark.
void HudGlyphStream::append_lines() {
    const int i = int(lines_.size());
    HudRandom rng(HudRandom::Mix(seed_, uint64_t(i) + 1));
    std::vector<int> line;
    bool blank = false;
    if (paragraph_left_ == 0) {
        paragraph_left_ = 3 + rng.below(6);
        blank = i > 0;
    }
    if (!blank) {
        --paragraph_left_;
        const int target = paragraph_left_ == 0 ? 6 + rng.below(14) : 18 + rng.below(17);
        int cells = 0;
        while (cells < target) {
            if (sentence_left_ <= 0) sentence_left_ = 4 + rng.below(7);
            const std::vector<int>& word =
                lexicon_[size_t(rng.zipf(int(lexicon_.size()), 0.75))];
            if (cells > 0 && cells + int(word.size()) > target + 3) break;
            if (!line.empty()) line.push_back(-1);
            line.insert(line.end(), word.begin(), word.end());
            cells += int(word.size()) + 1;
            if (--sentence_left_ == 0) line.push_back(sentence_mark());
        }
    }
    lines_.push_back(line);
    end_.push_back((end_.empty() ? 0 : end_.back()) + int64_t(line.size()) + 1);
}

const std::vector<int>& HudGlyphStream::line(int i) {
    ensure_line(i);
    return lines_[size_t(i)];
}

} // namespace kaos::reactor
