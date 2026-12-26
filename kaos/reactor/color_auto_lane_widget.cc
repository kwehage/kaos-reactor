#include "kaos/reactor/color_auto_lane_widget.h"

#include <QColorDialog>
#include <QDialog>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace kaos::reactor {

ColorAutoLaneWidget::ColorAutoLaneWidget(const QString& label, QWidget* parent)
    : QWidget(parent), label_(label) {
    setFixedHeight(40);
    setMouseTracking(true);
}

QRect ColorAutoLaneWidget::lane_rect() const {
    return QRect(0, 2, width(), height() - 4);
}

int ColorAutoLaneWidget::t_to_x(float t) const {
    const QRect r = lane_rect();
    return r.left() + int(t * float(r.width()));
}

float ColorAutoLaneWidget::x_to_t(int x) const {
    const QRect r = lane_rect();
    return std::clamp(float(x - r.left()) / float(r.width()), 0.f, 1.f);
}

int ColorAutoLaneWidget::hit_test(QPoint pos) const {
    for (int i = 0; i < int(keyframes_.size()); ++i) {
        if (std::abs(pos.x() - t_to_x(keyframes_[i].t)) <= kHitRadius)
            return i;
    }
    return -1;
}

QColor ColorAutoLaneWidget::color_at(float t) const {
    if (keyframes_.empty()) return QColor(255, 255, 255, 255);
    if (keyframes_.size() == 1 || t <= keyframes_.front().t)
        return keyframes_.front().color;
    if (t >= keyframes_.back().t)
        return keyframes_.back().color;

    for (size_t i = 0; i + 1 < keyframes_.size(); ++i) {
        if (t >= keyframes_[i].t && t <= keyframes_[i + 1].t) {
            const float a   = (t - keyframes_[i].t)
                            / (keyframes_[i + 1].t - keyframes_[i].t);
            const QColor& c0 = keyframes_[i].color;
            const QColor& c1 = keyframes_[i + 1].color;
            return QColor(
                int(std::round(c0.red()   + a * (c1.red()   - c0.red()))),
                int(std::round(c0.green() + a * (c1.green() - c0.green()))),
                int(std::round(c0.blue()  + a * (c1.blue()  - c0.blue()))),
                int(std::round(c0.alpha() + a * (c1.alpha() - c0.alpha())))
            );
        }
    }
    return keyframes_.back().color;
}

void ColorAutoLaneWidget::set_position(float t) {
    position_ = t;
    update();
}

void ColorAutoLaneWidget::set_keyframes(std::vector<ColorKeyframe> kf) {
    std::sort(kf.begin(), kf.end(),
              [](const ColorKeyframe& a, const ColorKeyframe& b) { return a.t < b.t; });
    keyframes_ = std::move(kf);
    emit lane_changed();
    update();
}

void ColorAutoLaneWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    p.fillRect(rect(), QColor(0x12, 0x12, 0x12));

    const QRect r = lane_rect();

    // Background: gradient preview of the color animation.
    if (keyframes_.size() >= 2) {
        QLinearGradient grad(r.left(), 0, r.right(), 0);
        for (const auto& kf : keyframes_) {
            QColor c = kf.color;
            c.setAlpha(160);
            grad.setColorAt(double(kf.t), c);
        }
        p.fillRect(r, grad);
    } else if (keyframes_.size() == 1) {
        QColor c = keyframes_[0].color;
        c.setAlpha(80);
        p.fillRect(r, c);
    } else {
        p.fillRect(r, QColor(0x1a, 0x1a, 0x1a));
    }

    p.setPen(QColor(0x2a, 0x2a, 0x2a));
    p.drawRect(r);

    // Keyframe markers.
    for (int i = 0; i < int(keyframes_.size()); ++i) {
        const int  kx   = t_to_x(keyframes_[i].t);
        const bool drag = (i == dragging_);

        p.setPen(QPen(QColor(0, 0, 0, 120), kMarkerHalfW * 2 + 2));
        p.drawLine(kx, r.top() + 1, kx, r.bottom() - 1);

        p.setPen(QPen(keyframes_[i].color, kMarkerHalfW * 2));
        p.drawLine(kx, r.top() + 1, kx, r.bottom() - 1);

        if (drag) {
            p.setPen(QPen(Qt::white, 1));
            p.drawLine(kx, r.top() + 1, kx, r.bottom() - 1);
        }

        // Triangle handle at top.
        const QPolygon tri({
            QPoint(kx,                  r.top() + 1),
            QPoint(kx - kMarkerHalfW,   r.top() + 1 + kMarkerHalfW * 2),
            QPoint(kx + kMarkerHalfW,   r.top() + 1 + kMarkerHalfW * 2),
        });
        p.setPen(Qt::NoPen);
        p.setBrush(drag ? Qt::white : keyframes_[i].color);
        p.drawPolygon(tri);
    }

    // Playhead.
    const int ph_x = t_to_x(position_);
    p.setPen(QPen(QColor(0xe0, 0xe0, 0xe0), 1));
    p.drawLine(ph_x, r.top(), ph_x, r.bottom());

    // Color swatch at playhead position.
    if (!keyframes_.empty()) {
        p.setPen(QPen(Qt::white, 1));
        p.setBrush(color_at(position_));
        p.drawEllipse(QPointF(ph_x, r.center().y()), 3.0, 3.0);
    }

    // Label overlay.
    {
        QFont f = p.font();
        f.setPointSize(9);
        p.setFont(f);
        const QFontMetrics fm(f);
        const QRect tb  = fm.boundingRect(label_);
        const int   pad = 3;
        const int   tx  = r.left() + pad;
        const int   ty  = r.bottom() - tb.height() - pad + 1;
        const QRect bg  = QRect(tx - 1, ty - 1, tb.width() + 3, tb.height() + 2);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x1a, 0x1a, 0x1a, 180));
        p.drawRect(bg);
        p.setPen(QColor(0x66, 0x66, 0x66));
        p.drawText(tx, ty + tb.height() - fm.descent(), label_);
    }

    p.setPen(QColor(0x22, 0x22, 0x22));
    p.drawLine(0, height() - 1, width(), height() - 1);
}

void ColorAutoLaneWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;

    const int idx = hit_test(event->pos());
    if (idx >= 0) {
        dragging_ = idx;
    } else if (lane_rect().contains(event->pos())) {
        const float t = x_to_t(event->pos().x());
        QColorDialog dlg(this);
        dlg.setWindowTitle(label_);
        dlg.setOption(QColorDialog::ShowAlphaChannel);
        dlg.setOption(QColorDialog::DontUseNativeDialog);
        dlg.setCurrentColor(color_at(t));
        if (dlg.exec() != QDialog::Accepted) { update(); return; }
        const QColor c = dlg.selectedColor();
        if (c.isValid()) {
            ColorKeyframe kf{t, c};
            auto it = std::lower_bound(keyframes_.begin(), keyframes_.end(), kf,
                [](const ColorKeyframe& a, const ColorKeyframe& b) { return a.t < b.t; });
            dragging_ = int(it - keyframes_.begin());
            keyframes_.insert(it, kf);
            emit lane_changed();
        }
    }
    update();
}

void ColorAutoLaneWidget::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_ < 0 || !(event->buttons() & Qt::LeftButton)) return;

    ColorKeyframe kf = keyframes_[dragging_];
    kf.t = x_to_t(event->pos().x());
    keyframes_.erase(keyframes_.begin() + dragging_);
    auto it = std::lower_bound(keyframes_.begin(), keyframes_.end(), kf,
        [](const ColorKeyframe& a, const ColorKeyframe& b) { return a.t < b.t; });
    dragging_ = int(it - keyframes_.begin());
    keyframes_.insert(it, kf);

    emit lane_changed();
    update();
}

void ColorAutoLaneWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        dragging_ = -1;
        update();
    }
}

void ColorAutoLaneWidget::contextMenuEvent(QContextMenuEvent* event) {
    const int idx = hit_test(event->pos());
    if (idx < 0) return;

    QMenu   menu(this);
    auto* edit_act = menu.addAction("Edit Color…");
    auto* del_act  = menu.addAction("Delete");
    const QAction* chosen = menu.exec(event->globalPos());

    if (chosen == del_act) {
        keyframes_.erase(keyframes_.begin() + idx);
        emit lane_changed();
        update();
    } else if (chosen == edit_act) {
        QColorDialog dlg(this);
        dlg.setWindowTitle(label_);
        dlg.setOption(QColorDialog::ShowAlphaChannel);
        dlg.setOption(QColorDialog::DontUseNativeDialog);
        dlg.setCurrentColor(keyframes_[idx].color);
        const QColor c = (dlg.exec() == QDialog::Accepted) ? dlg.selectedColor() : QColor{};
        if (c.isValid()) {
            keyframes_[idx].color = c;
            emit lane_changed();
            update();
        }
    }
}

} // namespace kaos::reactor
