#include "kaos/reactor/image_offset_widget.h"

#include <QMouseEvent>
#include <QPainter>
#include <QSizePolicy>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace kaos::reactor {

ImageOffsetWidget::ImageOffsetWidget(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(110);
    setCursor(Qt::OpenHandCursor);
    setMouseTracking(false);
}

void ImageOffsetWidget::set_image(const QImage& img) {
    image_ = img;
    update();
}

void ImageOffsetWidget::set_aspect_ratio(float ar) {
    ar_ = ar > 0.f ? ar : 16.f / 9.f;
    update();
}

void ImageOffsetWidget::set_position(float pan_x, float pan_y, float zoom) {
    pan_x_ = pan_x;
    pan_y_ = pan_y;
    zoom_  = std::clamp(zoom, 0.1f, 20.f);
    update();
}

QRect ImageOffsetWidget::frame_rect() const {
    const int pad = 3;
    const int w   = width()  - pad * 2;
    const int h   = height() - pad * 2;
    int fw = w;
    int fh = static_cast<int>(fw / ar_);
    if (fh > h) {
        fh = h;
        fw = static_cast<int>(fh * ar_);
    }
    return QRect(pad + (w - fw) / 2, pad + (h - fh) / 2, fw, fh);
}

void ImageOffsetWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    const QRect fr = frame_rect();
    p.fillRect(rect(), QColor(18, 18, 18));
    p.fillRect(fr, QColor(10, 10, 10));

    if (!image_.isNull() && fr.width() > 0 && fr.height() > 0) {
        const float img_ar  = float(image_.width()) / float(image_.height());
        const float view_ar = ar_;
        const float zoom    = zoom_;

        const float u1_min = 0.5f * (1.f - 1.f / zoom) - pan_x_;
        const float u1_max = 0.5f * (1.f + 1.f / zoom) - pan_x_;
        const float v1_min = 0.5f * (1.f - 1.f / zoom) - pan_y_;
        const float v1_max = 0.5f * (1.f + 1.f / zoom) - pan_y_;

        float sx0, sx1, sy0, sy1;
        if (img_ar > view_ar) {
            const float frac = view_ar / img_ar;
            sx0 = (1.f - frac) * 0.5f + u1_min * frac;
            sx1 = (1.f - frac) * 0.5f + u1_max * frac;
            sy0 = v1_min;
            sy1 = v1_max;
        } else {
            const float frac = img_ar / view_ar;
            sx0 = u1_min;
            sx1 = u1_max;
            sy0 = (1.f - frac) * 0.5f + v1_min * frac;
            sy1 = (1.f - frac) * 0.5f + v1_max * frac;
        }

        const float iw = float(image_.width());
        const float ih = float(image_.height());
        QRectF src(sx0 * iw, sy0 * ih, (sx1 - sx0) * iw, (sy1 - sy0) * ih);
        p.drawImage(fr, image_, src);
    }

    // Border + subtle grid
    p.setPen(QPen(QColor(52, 52, 52), 1));
    for (int i = 1; i <= 2; ++i) {
        p.drawLine(fr.x() + fr.width() * i / 3, fr.y(),
                   fr.x() + fr.width() * i / 3, fr.y() + fr.height());
        p.drawLine(fr.x(), fr.y() + fr.height() * i / 3,
                   fr.x() + fr.width(), fr.y() + fr.height() * i / 3);
    }
    p.setPen(QPen(QColor(75, 75, 75), 1));
    p.drawRect(fr.adjusted(0, 0, -1, -1));
}

void ImageOffsetWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        drag_last_ = event->pos();
        setCursor(Qt::ClosedHandCursor);
    }
}

void ImageOffsetWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!(event->buttons() & Qt::LeftButton)) return;
    const QRect fr = frame_rect();
    if (fr.width() <= 0 || fr.height() <= 0) return;

    const QPoint delta = event->pos() - drag_last_;
    drag_last_ = event->pos();

    // Dragging right/down = seeing more of the right/bottom of the image.
    pan_x_ += float(delta.x()) / float(fr.width())  / zoom_;
    pan_y_ += float(delta.y()) / float(fr.height()) / zoom_;
    update();
    emit_position();
}

void ImageOffsetWidget::wheelEvent(QWheelEvent* event) {
    const float steps = float(event->angleDelta().y()) / 120.f;
    zoom_ = std::clamp(zoom_ * std::pow(1.15f, steps), 0.1f, 20.f);
    update();
    emit_position();
}

void ImageOffsetWidget::mouseReleaseEvent(QMouseEvent*) {
    setCursor(Qt::OpenHandCursor);
}

void ImageOffsetWidget::emit_position() {
    emit position_changed(pan_x_, pan_y_, zoom_);
}

} // namespace kaos::reactor
