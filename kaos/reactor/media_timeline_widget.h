#pragma once

#include <QImage>
#include <QString>
#include <QWidget>

#include <vector>

namespace kaos::reactor {

// MIME type for dragging a staged asset into the media timeline.
// Payload is UTF-8 "<path>\n<0|1 is_video>".
inline constexpr const char* kMediaMimeType = "application/x-kaos-media";

// Shortest stretch of source video a trim must leave.
inline constexpr float kMinSourceMs = 100.f;

// Settings made per asset in the side panel; every clip of the asset shares them.
struct ClipSettings {
    float trim_ms{0.f};      // source time skipped at the head (videos only)
    float trim_end_ms{0.f};  // source time dropped at the tail (videos only)
    float fade_in_ms{0.f};   // picture from black, and the clip's own audio with it
    float fade_out_ms{0.f};
    bool  use_audio{false};  // the video's own audio plays in the soundtrack
};

// A single image/video placed on the media timeline. Positions are normalized
// to [0,1] over the full timeline (audio) duration so the lane maps time→pixels
// identically to the waveform and automation lanes above/below it.
struct MediaClip : ClipSettings {
    QString path;
    bool    is_video{false};
    float   start_t{0.f};     // normalized start
    float   duration_t{1.f};  // normalized span
    float   native_ms{0.f};   // source video length; 0 for images / not yet known
    float   laid_trim_ms{0.f};     // trims at the last layout, to spot a change
    float   laid_trim_end_ms{0.f};
    QImage  thumb;            // cached thumbnail for painting
};

// Playing time left in a video after its trims; 0 if its length is not known.
double footage_ms(const MediaClip& c);

// Keeps trims within a source `native_ms` long.
void clamp_trims(ClipSettings& s, float native_ms);

// Source position for a point `local_ms` into a video clip. The clip plays from
// trim_ms to end_ms (0 = unknown), then loops back to trim_ms.
double clip_source_ms(double local_ms, double trim_ms, double end_ms);

// Lays clips out on a timeline whose length comes from the clips themselves, and
// returns that length in ms. Positions come in normalized to timeline_ms and go
// out normalized to the result.
//  - A clip playing its own audio never outlasts its footage (no looping).
//  - When a video's trim changed, a clip that ran to the end of its footage still
//    does. A trimmed start pulls every later-starting clip along; a trimmed end
//    pulls the clips that outlast it, leaving ones laid over it in place.
//  - `initial`: switching over from a song-length timeline. Clips that filled it
//    are cut to their footage, or to the end of the clip audio.
double layout_clips(std::vector<MediaClip>& clips, double timeline_ms, bool initial);

// The active source(s) at a given time. When `b` is set (>=0) the two clips
// overlap and the preview crossfades A→B by `alpha`.
struct ActiveMedia {
    int   a{-1};      // primary clip index (-1 = gap / nothing)
    int   b{-1};      // secondary clip index during a crossfade (-1 = none)
    float alpha{0.f}; // A→B blend within the overlap
};

class MediaTimelineWidget : public QWidget {
    Q_OBJECT
public:
    explicit MediaTimelineWidget(QWidget* parent = nullptr);

    const std::vector<MediaClip>& clips() const { return clips_; }
    void set_clips(std::vector<MediaClip> clips);
    void add_clip(MediaClip clip);
    void remove_clips_for_path(const QString& path);
    void clear();

    bool is_dragging() const { return drag_idx_ >= 0; }
    void set_position(float t);   // normalized playhead 0–1
    // Records a source video's length once known, on every clip that uses it.
    void set_native_ms(const QString& path, float ms);
    void apply_settings(const QString& path, const ClipSettings& s);
    // Real length of the lane, for length entry; 0 while there is none.
    void set_timeline_ms(double ms) { timeline_ms_ = ms; }
    // Elastic: the timeline takes its length from the clips, so they may be placed
    // or stretched past its current end (the app then re-lays them out).
    void set_elastic(bool on);
    // A name drawn faintly in the lane, e.g. for an overlay layer's lane.
    void set_label(const QString& label) { label_ = label; update(); }
    ActiveMedia media_at(float t) const;

signals:
    void clips_changed();
    // A media asset was dropped from the staging box; the app fills in the
    // thumbnail / native length and calls add_clip().
    void clip_dropped(const QString& path, bool is_video, float start_t);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    enum class Drag { None, Move, ResizeLeft, ResizeRight };

    QRect lane_rect() const;
    int   clip_at(QPoint pos, Drag* edge) const;  // topmost clip under pos
    float pixel_to_t(int x) const;
    float max_t() const { return elastic_ ? 1000.f : 1.f; }
    void  set_clip_length(int idx, double ms);
    void  sort_clips();
    // True if a video clip occupying [start, start+dur) would overlap any other
    // video clip (excluding ignore_idx). Video clips may not overlap each other.
    bool  would_video_overlap(int ignore_idx, float start, float dur) const;

    std::vector<MediaClip> clips_;
    float position_{0.f};
    double timeline_ms_{0.0};
    bool   elastic_{false};
    QString label_;

    int   drag_idx_{-1};
    Drag  drag_mode_{Drag::None};
    float drag_grab_dt_{0.f};  // offset from clip start to grab point (Move)

    static constexpr int   kEdgePx    = 6;
    static constexpr float kMinSpan   = 0.01f;
};

} // namespace kaos::reactor
