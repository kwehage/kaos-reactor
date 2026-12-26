#include "kaos/reactor/media_timeline_widget.h"

#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

double footage_ms(const MediaClip& c) {
    if (!c.is_video || c.native_ms <= 0.f) return 0.0;
    return std::max(1.0, double(c.native_ms) - c.trim_ms - c.trim_end_ms);
}

void clamp_trims(ClipSettings& s, float native_ms) {
    const float room = std::max(0.f, native_ms - kMinSourceMs);
    s.trim_ms     = std::clamp(s.trim_ms, 0.f, room);
    s.trim_end_ms = std::clamp(s.trim_end_ms, 0.f, room - s.trim_ms);
}

double clip_source_ms(double local_ms, double trim_ms, double end_ms) {
    local_ms = std::max(0.0, local_ms);
    trim_ms  = std::max(0.0, trim_ms);
    if (end_ms <= 0.0) return trim_ms + local_ms;
    if (trim_ms >= end_ms) trim_ms = 0.0;  // source replaced by a shorter file
    return trim_ms + std::fmod(local_ms, end_ms - trim_ms);
}

double layout_clips(std::vector<MediaClip>& clips, double timeline_ms, bool initial) {
    constexpr double kTolMs = 5.0;
    struct Span { double s, e; bool to_end; };
    std::vector<Span> spans;
    std::vector<int>  order;
    for (const MediaClip& c : clips) {
        order.push_back(int(order.size()));
        const double s = c.start_t * timeline_ms;
        spans.push_back({s, s + c.duration_t * timeline_ms,
                         c.start_t + c.duration_t >= 0.999f});
    }
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return spans[a].s < spans[b].s; });

    double audio_end = 0.0;
    for (int i : order) {
        MediaClip& c = clips[i];
        Span&      p = spans[i];
        if (initial) {
            c.laid_trim_ms     = c.trim_ms;
            c.laid_trim_end_ms = c.trim_end_ms;
        }
        if (!c.is_video || c.native_ms <= 0.f) continue;
        const double before  = double(c.native_ms) - c.laid_trim_ms - c.laid_trim_end_ms;
        const double footage = footage_ms(c);
        const double len     = p.e - p.s;
        const bool   head    = std::abs(c.trim_ms - c.laid_trim_ms) > 0.01f;
        const bool   tail    = std::abs(c.trim_end_ms - c.laid_trim_end_ms) > 0.01f;
        const bool   trimmed = head || tail;
        double new_len = len;
        if (initial && c.use_audio && p.to_end)
            new_len = footage;
        else if (trimmed && (c.use_audio || len <= before + kTolMs))
            new_len = len >= before - kTolMs ? footage : std::min(len, footage);
        else if (c.use_audio)
            new_len = std::min(len, footage);

        if (trimmed && len <= before + kTolMs) {
            const double delta = new_len - len;
            const double delta_tail = !tail ? 0.0
                : !head ? delta
                : len >= before - kTolMs ? double(c.laid_trim_end_ms) - c.trim_end_ms : 0.0;
            for (Span& q : spans) {
                if (q.s <= p.s + 0.5) continue;
                const double d = q.e - q.s;
                const bool outlasts = q.e > p.e + kTolMs || q.s >= p.e - kTolMs;
                q.s = std::max(p.s + 1.0,
                               q.s + (delta - delta_tail) + (outlasts ? delta_tail : 0.0));
                q.e = q.s + d;
            }
        }
        p.e = p.s + new_len;
        c.laid_trim_ms     = c.trim_ms;
        c.laid_trim_end_ms = c.trim_end_ms;
        if (c.use_audio) audio_end = std::max(audio_end, p.e);
    }

    double total = 0.0;
    for (size_t i = 0; i < clips.size(); ++i) {
        Span& p = spans[i];
        if (initial && !clips[i].use_audio && p.to_end && p.s < audio_end) p.e = audio_end;
        total = std::max(total, p.e);
    }
    if (clips.empty()) total = timeline_ms;
    total = std::max(total, 500.0);

    for (size_t i = 0; i < clips.size(); ++i) {
        clips[i].start_t    = float(spans[i].s / total);
        clips[i].duration_t = float((spans[i].e - spans[i].s) / total);
    }
    return total;
}

MediaTimelineWidget::MediaTimelineWidget(QWidget* parent) : QWidget(parent) {
    setFixedHeight(56);
    setMouseTracking(true);
    setAcceptDrops(true);
}

QRect MediaTimelineWidget::lane_rect() const {
    return QRect(0, 2, width(), height() - 4);
}

float MediaTimelineWidget::pixel_to_t(int x) const {
    const QRect r = lane_rect();
    if (r.width() <= 0) return 0.f;
    return std::clamp(float(x - r.left()) / float(r.width()), 0.f, 1.f);
}

void MediaTimelineWidget::sort_clips() {
    std::stable_sort(clips_.begin(), clips_.end(),
        [](const MediaClip& a, const MediaClip& b) { return a.start_t < b.start_t; });
}

void MediaTimelineWidget::set_clips(std::vector<MediaClip> clips) {
    clips_ = std::move(clips);
    sort_clips();
    emit clips_changed();
    update();
}

bool MediaTimelineWidget::would_video_overlap(int ignore_idx, float start, float dur) const {
    const float end = start + dur;
    for (int j = 0; j < int(clips_.size()); ++j) {
        if (j == ignore_idx || !clips_[j].is_video) continue;
        const float js = clips_[j].start_t;
        const float je = js + clips_[j].duration_t;
        if (start < je && js < end) return true;  // intervals intersect
    }
    return false;
}

void MediaTimelineWidget::add_clip(MediaClip clip) {
    const float min_span = elastic_ ? 0.0001f : kMinSpan;
    clip.start_t    = std::clamp(clip.start_t, 0.f, max_t() - min_span);
    clip.duration_t = std::clamp(clip.duration_t, min_span, max_t() - clip.start_t);

    // A dropped video clip may not overlap another video clip: trim its span to
    // stop at the next video clip; if it starts inside one, snap past that clip.
    if (clip.is_video) {
        for (int j = 0; j < int(clips_.size()); ++j) {
            if (!clips_[j].is_video) continue;
            const float js = clips_[j].start_t;
            const float je = js + clips_[j].duration_t;
            if (clip.start_t >= js && clip.start_t < je)  // starts inside j
                clip.start_t = std::min(je, max_t() - min_span);
        }
        float max_end = max_t();
        for (int j = 0; j < int(clips_.size()); ++j) {
            if (!clips_[j].is_video) continue;
            const float js = clips_[j].start_t;
            if (js >= clip.start_t) max_end = std::min(max_end, js);
        }
        clip.duration_t = std::min(clip.duration_t, std::max(min_span, max_end - clip.start_t));
    }

    clips_.push_back(std::move(clip));
    sort_clips();
    emit clips_changed();
    update();
}

void MediaTimelineWidget::remove_clips_for_path(const QString& path) {
    const auto before = clips_.size();
    clips_.erase(std::remove_if(clips_.begin(), clips_.end(),
                    [&](const MediaClip& c) { return c.path == path; }),
                 clips_.end());
    if (clips_.size() != before) {
        emit clips_changed();
        update();
    }
}

void MediaTimelineWidget::clear() {
    if (clips_.empty()) return;
    clips_.clear();
    emit clips_changed();
    update();
}

void MediaTimelineWidget::set_position(float t) {
    position_ = std::clamp(t, 0.f, 1.f);
    update();
}

void MediaTimelineWidget::set_native_ms(const QString& path, float ms) {
    if (ms <= 0.f) return;
    for (MediaClip& c : clips_) {
        if (!c.is_video || c.path != path) continue;
        c.native_ms = ms;
        clamp_trims(c, ms);
    }
    update();
}

void MediaTimelineWidget::apply_settings(const QString& path, const ClipSettings& s) {
    bool found = false;
    for (MediaClip& c : clips_) {
        if (c.path != path) continue;
        static_cast<ClipSettings&>(c) = s;
        if (!elastic_) {
            c.laid_trim_ms     = s.trim_ms;
            c.laid_trim_end_ms = s.trim_end_ms;
        }
        found = true;
    }
    if (!found) return;
    emit clips_changed();
    update();
}

void MediaTimelineWidget::set_elastic(bool on) {
    if (elastic_ == on) return;
    elastic_ = on;
    if (on) return;
    for (MediaClip& c : clips_) {
        c.start_t      = std::min(c.start_t, 1.f - kMinSpan);
        c.duration_t   = std::min(c.duration_t, 1.f - c.start_t);
        c.laid_trim_ms     = c.trim_ms;
        c.laid_trim_end_ms = c.trim_end_ms;
    }
    update();
}

void MediaTimelineWidget::set_clip_length(int idx, double ms) {
    if (timeline_ms_ <= 0.0) return;
    MediaClip& c = clips_[idx];
    float end = c.start_t + std::max(float(ms / timeline_ms_), elastic_ ? 0.f : kMinSpan);
    end = std::min(end, max_t());
    if (c.is_video)
        for (const MediaClip& o : clips_)
            if (&o != &c && o.is_video && o.start_t > c.start_t) end = std::min(end, o.start_t);
    c.duration_t = end - c.start_t;
    emit clips_changed();
    update();
}

ActiveMedia MediaTimelineWidget::media_at(float t) const {
    // Back-to-back clips can miss or overlap each other by a rounding error; treat
    // up to 1 ms as touching, or a frame landing on the cut would come out black.
    const float eps = timeline_ms_ > 0.0 ? float(1.0 / timeline_ms_) : 0.f;

    // Collect clips covering t (already sorted by start_t).
    int covering[2] = {-1, -1};
    int count = 0;
    for (int i = 0; i < int(clips_.size()); ++i) {
        const MediaClip& c = clips_[i];
        if (t >= c.start_t - eps && t < c.start_t + c.duration_t) {
            // Keep the two with the largest start_t (most recent).
            if (count < 2) {
                covering[count++] = i;
            } else {
                covering[0] = covering[1];
                covering[1] = i;
            }
        }
    }

    ActiveMedia m;
    if (count == 0) return m;
    if (count == 1) { m.a = covering[0]; return m; }

    // Two overlapping clips: earlier (a) fades into later (b).
    int e = covering[0], l = covering[1];
    if (clips_[e].start_t > clips_[l].start_t) std::swap(e, l);
    const float overlap_start = clips_[l].start_t;
    const float overlap_end   = clips_[e].start_t + clips_[e].duration_t;
    if (overlap_end - overlap_start <= eps) { m.a = l; return m; }
    m.a = e;
    m.b = l;
    if (overlap_end > overlap_start)
        m.alpha = std::clamp((t - overlap_start) / (overlap_end - overlap_start), 0.f, 1.f);
    else
        m.alpha = 1.f;
    return m;
}

int MediaTimelineWidget::clip_at(QPoint pos, Drag* edge) const {
    const QRect r = lane_rect();
    // Iterate back-to-front so the topmost (latest start / last drawn) wins.
    for (int i = int(clips_.size()) - 1; i >= 0; --i) {
        const MediaClip& c = clips_[i];
        const int x0 = r.left() + int(c.start_t * r.width());
        const int x1 = r.left() + int((c.start_t + c.duration_t) * r.width());
        if (pos.x() < x0 - kEdgePx || pos.x() > x1 + kEdgePx) continue;
        if (pos.y() < r.top() || pos.y() > r.bottom()) continue;
        if (edge) {
            if (std::abs(pos.x() - x1) <= kEdgePx)      *edge = Drag::ResizeRight;
            else if (std::abs(pos.x() - x0) <= kEdgePx) *edge = Drag::ResizeLeft;
            else                                        *edge = Drag::Move;
        }
        return i;
    }
    return -1;
}

void MediaTimelineWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor(0x12, 0x12, 0x12));

    const QRect r = lane_rect();
    p.fillRect(r, QColor(0x0e, 0x0e, 0x0e));
    p.setPen(QColor(0x2a, 0x2a, 0x2a));
    p.drawRect(r);
    if (!label_.isEmpty()) {
        p.setPen(QColor(0x50, 0x50, 0x50));
        p.drawText(r.adjusted(6, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   clips_.empty() ? label_ + " — drop media here" : label_);
    }

    for (int i = 0; i < int(clips_.size()); ++i) {
        const MediaClip& c = clips_[i];
        const int x0 = r.left() + int(c.start_t * r.width());
        const int x1 = r.left() + int((c.start_t + c.duration_t) * r.width());
        QRect cr(x0, r.top() + 2, std::max(2, x1 - x0), r.height() - 4);

        p.save();
        p.setClipRect(cr);
        // Scale the thumbnail to the lane height (preserving aspect), then repeat
        // it horizontally across the clip's full width.
        if (!c.thumb.isNull()) {
            const QImage tile = c.thumb.scaledToHeight(cr.height(), Qt::SmoothTransformation);
            const int tw = std::max(1, tile.width());
            for (int x = cr.left(); x < cr.right(); x += tw)
                p.drawImage(QPoint(x, cr.top()), tile);
            p.fillRect(cr, QColor(0, 0, 0, 60));  // slight darken for label legibility
        } else {
            p.fillRect(cr, QColor(0x25, 0x2a, 0x30));
        }
        // Fades: dark wedges, black at the clip's edge.
        if (timeline_ms_ > 0.0) {
            const double px_per_ms = r.width() / timeline_ms_;
            const double in_px  = std::min(c.fade_in_ms  * px_per_ms, double(cr.width()));
            const double out_px = std::min(c.fade_out_ms * px_per_ms, double(cr.width()));
            const double top = cr.top(), bot = cr.bottom() + 1;
            const double lft = cr.left(), rgt = cr.right() + 1;
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 190));
            if (in_px > 0.0)
                p.drawPolygon(QPolygonF{{lft, top}, {lft + in_px, top}, {lft, bot}});
            if (out_px > 0.0)
                p.drawPolygon(QPolygonF{{rgt, top}, {rgt - out_px, top}, {rgt, bot}});
        }
        p.restore();

        p.setPen(QPen(c.is_video ? QColor(0x66, 0xbb, 0xee) : QColor(0x88, 0x88, 0x88), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(cr.adjusted(0, 0, -1, -1));

        // Filename label
        QString name = QFileInfo(c.path).fileName();
        if (c.use_audio) name.prepend(QString::fromUtf8("\u266a "));
        QStringList trims;
        if (c.is_video && c.trim_ms >= 1.f)
            trims << QString("+%1s").arg(c.trim_ms / 1000.f, 0, 'f', 2);
        if (c.is_video && c.trim_end_ms >= 1.f)
            trims << QString("-%1s").arg(c.trim_end_ms / 1000.f, 0, 'f', 2);
        if (!trims.isEmpty()) name.prepend("[" + trims.join(" ") + "] ");
        QFont f = p.font();
        f.setPointSize(8);
        p.setFont(f);
        p.setPen(QColor(0xee, 0xee, 0xee));
        p.drawText(cr.adjusted(4, 2, -4, -2),
                   Qt::AlignLeft | Qt::AlignTop | Qt::TextSingleLine,
                   QFontMetrics(f).elidedText(name, Qt::ElideRight, cr.width() - 8));
    }

    // Playhead
    const int ph_x = r.left() + int(position_ * r.width());
    p.setPen(QPen(QColor(0xe0, 0xe0, 0xe0), 1));
    p.drawLine(ph_x, r.top(), ph_x, r.bottom());

    // Bottom separator
    p.setPen(QColor(0x22, 0x22, 0x22));
    p.drawLine(0, height() - 1, width(), height() - 1);
}

void MediaTimelineWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    Drag edge = Drag::None;
    const int idx = clip_at(event->pos(), &edge);
    if (idx < 0) return;
    drag_idx_  = idx;
    drag_mode_ = edge;
    drag_grab_dt_ = pixel_to_t(int(event->position().x())) - clips_[idx].start_t;
}

void MediaTimelineWidget::mouseMoveEvent(QMouseEvent* event) {
    if (drag_idx_ < 0 || !(event->buttons() & Qt::LeftButton)) {
        // Hover cursor hint for edges.
        Drag edge = Drag::None;
        const int idx = clip_at(event->pos(), &edge);
        if (idx >= 0 && (edge == Drag::ResizeLeft || edge == Drag::ResizeRight))
            setCursor(Qt::SizeHorCursor);
        else if (idx >= 0)
            setCursor(Qt::OpenHandCursor);
        else
            unsetCursor();
        return;
    }

    MediaClip& c = clips_[drag_idx_];
    const QRect lane = lane_rect();
    const float t = elastic_ && lane.width() > 0
        ? std::max(0.f, float(event->position().x() - lane.left()) / float(lane.width()))
        : pixel_to_t(int(event->position().x()));
    float ns = c.start_t, nd = c.duration_t;
    if (drag_mode_ == Drag::Move) {
        ns = std::clamp(t - drag_grab_dt_, 0.f, max_t() - c.duration_t);
    } else if (drag_mode_ == Drag::ResizeRight) {
        nd = std::clamp(t - c.start_t, kMinSpan, max_t() - c.start_t);
    } else if (drag_mode_ == Drag::ResizeLeft) {
        const float end = c.start_t + c.duration_t;
        ns = std::clamp(t, 0.f, end - kMinSpan);
        nd = end - ns;
    }
    // Video clips may not overlap other video clips — reject the candidate,
    // leaving the clip at its last valid position (it stops at the boundary).
    if (c.is_video && would_video_overlap(drag_idx_, ns, nd)) return;
    c.start_t    = ns;
    c.duration_t = nd;
    emit clips_changed();
    update();
}

void MediaTimelineWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    if (drag_idx_ >= 0) {
        drag_idx_  = -1;
        drag_mode_ = Drag::None;
        sort_clips();
        emit clips_changed();
        update();
    }
}

void MediaTimelineWidget::contextMenuEvent(QContextMenuEvent* event) {
    const int idx = clip_at(event->pos(), nullptr);
    if (idx < 0) return;
    QMenu menu(this);
    const MediaClip c = clips_[idx];  // a copy: clips_ may be re-laid while the menu is up
    QAction* length = menu.addAction("Set Length...");
    length->setEnabled(timeline_ms_ > 0.0);
    QAction* full = nullptr;
    if (c.is_video) {
        full = menu.addAction("Use Full Length");
        full->setEnabled(timeline_ms_ > 0.0 && c.native_ms > 0.f);
    }
    menu.addSeparator();
    QAction* del = menu.addAction("Delete Clip");

    QAction* chosen = menu.exec(event->globalPos());
    if (!chosen || idx >= int(clips_.size())) return;
    if (chosen == del) {
        clips_.erase(clips_.begin() + idx);
        emit clips_changed();
        update();
    } else if (chosen == full) {
        set_clip_length(idx, footage_ms(c));
    } else if (chosen == length) {
        bool ok = false;
        const double s = QInputDialog::getDouble(
            this, "Clip Length", "Length in seconds:", c.duration_t * timeline_ms_ / 1000.0,
            0.1, 24.0 * 3600.0, 2, &ok, Qt::WindowFlags(), 0.1);
        if (ok) set_clip_length(idx, s * 1000.0);
    }
}

void MediaTimelineWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasFormat(kMediaMimeType))
        event->acceptProposedAction();
}

void MediaTimelineWidget::dragMoveEvent(QDragMoveEvent* event) {
    if (event->mimeData()->hasFormat(kMediaMimeType))
        event->acceptProposedAction();
}

void MediaTimelineWidget::dropEvent(QDropEvent* event) {
    if (!event->mimeData()->hasFormat(kMediaMimeType)) return;
    const QByteArray data = event->mimeData()->data(kMediaMimeType);
    const QString payload = QString::fromUtf8(data);
    const int nl = payload.indexOf('\n');
    if (nl < 0) return;
    const QString path = payload.left(nl);
    const bool is_video = payload.mid(nl + 1).trimmed() == "1";
    const float start_t = pixel_to_t(int(event->position().x()));
    event->acceptProposedAction();
    emit clip_dropped(path, is_video, start_t);
}

} // namespace kaos::reactor
