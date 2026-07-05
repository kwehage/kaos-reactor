#pragma once

#include <QImage>
#include <QPoint>
#include <QWidget>

namespace kaos::reactor {

class ImageOffsetWidget : public QWidget {
    Q_OBJECT
public:
    explicit ImageOffsetWidget(QWidget* parent = nullptr);

    void set_image(const QImage& img);
    void set_aspect_ratio(float ar);
    void set_position(float pan_x, float pan_y, float zoom);

signals:
    void position_changed(float pan_x, float pan_y, float zoom);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    QRect  frame_rect() const;
    void   emit_position();

    QImage image_;
    float  ar_{16.f / 9.f};
    float  pan_x_{0.f};
    float  pan_y_{0.f};
    float  zoom_{1.f};
    QPoint drag_last_;
};

} // namespace kaos::reactor
