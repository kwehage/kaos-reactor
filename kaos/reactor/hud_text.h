#pragma once

#include <QPainterPath>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <vector>

namespace kaos::reactor {

// Where the HUD's typed text comes from.
enum HudSource {
    kHudSourceText = 0,   // the text in the panel, typed out and repeated
    kHudSourceCode,       // kaos-reactor's own C++ source, scrolling like a terminal
    kHudSourceGlyphs,     // an invented script, scrolling like a terminal
    kHudSourceFile,       // passages from random places in a text file, scrolling
    kHudSourceCount
};
// Their names in a project file's hud_setup.source.
inline constexpr const char* kHudSourceKeys[kHudSourceCount] = {"text", "code", "glyphs", "file"};

// A small deterministic random generator (SplitMix64), so every seed gives the
// same text on every machine.
class HudRandom {
public:
    explicit HudRandom(uint64_t seed) : state_(seed) {}
    uint64_t next();
    double   uniform();                 // [0, 1)
    int      below(int n);              // [0, n)
    // An index in [0, n) with weight 1 / (index + 1)^exponent: a few common, many rare.
    int      zipf(int n, double exponent);
    static uint64_t Mix(uint64_t a, uint64_t b);

private:
    uint64_t state_;
};

// An endless text made of lines, with the running count of characters at the
// end of each line, so the line being typed after `n` characters can be found.
// Lines are generated on demand and kept.
class HudLineStream {
public:
    virtual ~HudLineStream() = default;
    // The index of the line holding character `n`, and how many of its characters
    // are typed (a line's newline counts as one character).
    void locate(int64_t n, int* line, int* column);
    // Characters in line `i` (glyphs, or code characters).
    int length(int i);

protected:
    virtual void append_lines() = 0;   // adds at least one line
    void ensure(int64_t n);
    void ensure_line(int i);
    std::vector<int64_t> end_;          // characters up to and including line i's newline
};

// kaos-reactor's own source, embedded in the binary as the :/kaos_sources resource
// (every kaos/reactor/*.cc and *.h at build time). Passages of 18 to 60 lines are
// taken from files and starting lines picked by the seed, each after a header line
// naming the file and line, with tabs expanded and indentation kept.
class HudCodeStream : public HudLineStream {
public:
    explicit HudCodeStream(int seed);
    const QString& line(int i);
    bool           is_header(int i);
    // The embedded files, path relative to the repository and their lines.
    struct File {
        QString     path;
        QStringList lines;
    };
    static const std::vector<File>& Files();

protected:
    void append_lines() override;

private:
    HudRandom          rng_;
    int                chunk_{0};
    std::vector<QString> lines_;
    std::vector<bool>  header_;
};

// A text file the user loaded: passages of 4 to 24 lines from random places in it,
// picked by the seed, each starting at the top of a paragraph when one is near and
// separated by a blank line. Lines longer than kWrap columns are wrapped at a word
// boundary, so prose with one paragraph per line reads as well as verse or code.
class HudFileStream : public HudLineStream {
public:
    static constexpr int kWrap = 64;
    // `text` is the file's contents, already decoded.
    HudFileStream(const QString& text, int seed);
    const QString& line(int i);

protected:
    void append_lines() override;

private:
    HudRandom            rng_;
    int                  chunk_{0};
    QStringList          source_;   // the file, wrapped, without trailing blank lines
    std::vector<QString> lines_;
};

// An invented writing system: an alphabet of 40 to 80 glyphs built from strokes on
// a small grid (stems, bars, diagonals, arcs and dots, all at one stroke weight, on
// one baseline, with a style shared by the whole alphabet), a lexicon of words drawn
// from it with a few glyphs far more common than the rest, and lines of words of
// varied length with sentence marks and paragraph breaks. Everything follows from
// the seed.
class HudGlyphStream : public HudLineStream {
public:
    explicit HudGlyphStream(int seed);
    // Glyph indices of line i; -1 is a word gap.
    const std::vector<int>& line(int i);
    // Glyph `g` in a box from x 0 to width(g) and y from 0 (baseline) to -1 (top);
    // descenders reach below the baseline.
    const QPainterPath& glyph(int g) const { return glyphs_[size_t(g)]; }
    float               width(int g) const { return widths_[size_t(g)]; }
    int                 alphabet_size() const { return int(glyphs_.size()) - 1; }
    int                 sentence_mark() const { return int(glyphs_.size()) - 1; }

protected:
    void append_lines() override;

private:
    void make_alphabet(HudRandom& rng);
    void make_lexicon(HudRandom& rng);

    uint64_t                       seed_;
    std::vector<QPainterPath>      glyphs_;   // the alphabet, then the sentence mark
    std::vector<float>             widths_;
    std::vector<std::vector<int>>  lexicon_;
    std::vector<std::vector<int>>  lines_;
    int                            paragraph_left_{0};
    int                            sentence_left_{0};
};

} // namespace kaos::reactor
