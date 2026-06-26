#include "kaos/reactor/automation_lane_widget.h"

#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <cmath>

namespace kaos::reactor {

AutomationLaneWidget::AutomationLaneWidget(const QString& label, QWidget* parent)
    : QWidget(parent), label_(label) {
    setFixedHeight(40);
    setMouseTracking(true);
}

QRect AutomationLaneWidget::lane_rect() const {
    return QRect(0, 2, width(), height() - 4);
}

QPointF AutomationLaneWidget::point_to_pixel(const ControlPoint& cp) const {
    const QRect r = lane_rect();
    return QPointF(r.left() + cp.t * r.width(),
                   r.bottom() - cp.v * r.height());
}

ControlPoint AutomationLaneWidget::pixel_to_point(QPoint px) const {
    const QRect r = lane_rect();
    float t = std::clamp(float(px.x() - r.left()) / float(r.width()),  0.f, 1.f);
    float v = std::clamp(float(r.bottom() - px.y()) / float(r.height()), 0.f, 1.f);
    return {t, v};
}

int AutomationLaneWidget::hit_test(QPoint pos) const {
    const auto& pts = lane_.points();
    for (int i = 0; i < (int)pts.size(); ++i) {
        const QPointF px = point_to_pixel(pts[i]);
        const float dx = px.x() - pos.x();
        const float dy = px.y() - pos.y();
        if (std::sqrt(dx * dx + dy * dy) <= kPointRadius + 3)
            return i;
    }
    return -1;
}

void AutomationLaneWidget::set_position(float t) {
    position_ = t;
    update();
}

void AutomationLaneWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    p.fillRect(rect(), QColor(0x12, 0x12, 0x12));

    const QRect r = lane_rect();
    p.fillRect(r, QColor(0x1a, 0x1a, 0x1a));
    p.setPen(QColor(0x2a, 0x2a, 0x2a));
    p.drawRect(r);

    const auto& pts = lane_.points();

    if (pts.size() >= 2) {
        QPainterPath path;
        bool first = true;
        for (int x = r.left(); x <= r.right(); ++x) {
            const float t = float(x - r.left()) / float(r.width());
            const float v = lane_.evaluate(t);
            const float y = float(r.bottom()) - v * float(r.height());
            if (first) { path.moveTo(x, y); first = false; }
            else        path.lineTo(x, y);
        }
        p.setPen(QPen(QColor(0x44, 0x99, 0xdd), 1.5f));
        p.drawPath(path);
    } else if (pts.size() == 1) {
        const float y = float(r.bottom()) - pts[0].v * float(r.height());
        p.setPen(QPen(QColor(0x44, 0x99, 0xdd), 1.f, Qt::DashLine));
        p.drawLine(r.left(), int(y), r.right(), int(y));
    }

    // Playhead
    const int ph_x = r.left() + int(position_ * float(r.width()));
    p.setPen(QPen(QColor(0xe0, 0xe0, 0xe0), 1));
    p.drawLine(ph_x, r.top(), ph_x, r.bottom());

    // Current-value dot on playhead
    if (!lane_.empty()) {
        const float v = lane_.evaluate(position_);
        const int   y = r.bottom() - int(v * float(r.height()));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xee, 0xee, 0xee));
        p.drawEllipse(QPointF(ph_x, y), 3.0, 3.0);
    }

    // Control points
    for (int i = 0; i < (int)pts.size(); ++i) {
        const QPointF px = point_to_pixel(pts[i]);
        p.setPen(QPen(QColor(0x44, 0x99, 0xdd), 1.5f));
        p.setBrush(i == dragging_ ? QColor(0xee, 0xee, 0xee) : QColor(0x22, 0x22, 0x22));
        p.drawEllipse(px, double(kPointRadius), double(kPointRadius));
    }

    // Label overlay — bottom-left of the lane
    {
        QFont f = p.font();
        f.setPointSize(9);
        p.setFont(f);
        const QFontMetrics fm(f);
        const QRect text_bounds = fm.boundingRect(label_);
        const int pad  = 3;
        const int tx   = r.left() + pad;
        const int ty   = r.bottom() - text_bounds.height() - pad + 1;
        const QRect bg = QRect(tx - 1, ty - 1,
                               text_bounds.width() + 3, text_bounds.height() + 2);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x1a, 0x1a, 0x1a, 180));
        p.drawRect(bg);
        p.setPen(QColor(0x66, 0x66, 0x66));
        p.drawText(tx, ty + text_bounds.height() - fm.descent(), label_);
    }

    // Bottom separator
    p.setPen(QColor(0x22, 0x22, 0x22));
    p.drawLine(0, height() - 1, width(), height() - 1);
}

void AutomationLaneWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;

    int idx = hit_test(event->pos());
    if (idx >= 0) {
        dragging_ = idx;
    } else if (lane_rect().contains(event->pos())) {
        auto cp = pixel_to_point(event->pos());
        lane_.add_point(cp.t, cp.v);
        // Find newly inserted point by time
        const auto& pts = lane_.points();
        dragging_ = -1;
        for (int i = 0; i < (int)pts.size(); ++i) {
            if (pts[i].t == cp.t) { dragging_ = i; break; }
        }
        emit lane_changed();
    }
    update();
}

void AutomationLaneWidget::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_ < 0 || !(event->buttons() & Qt::LeftButton)) return;
    auto cp = pixel_to_point(event->pos());
    dragging_ = lane_.move_point(dragging_, cp.t, cp.v);
    emit lane_changed();
    update();
}

void AutomationLaneWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        dragging_ = -1;
        update();
    }
}

void AutomationLaneWidget::contextMenuEvent(QContextMenuEvent* event) {
    const int idx = hit_test(event->pos());
    if (idx < 0) return;

    QMenu menu(this);
    auto* del = menu.addAction("Delete Control Point");
    if (menu.exec(event->globalPos()) == del) {
        lane_.remove_point(idx);
        emit lane_changed();
        update();
    }
}

void AutomationLaneWidget::set_points(std::vector<ControlPoint> pts) {
    lane_.set_points(std::move(pts));
    emit lane_changed();
    update();
}

} // namespace kaos::reactor
