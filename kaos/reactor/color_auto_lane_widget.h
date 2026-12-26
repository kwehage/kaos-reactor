#pragma once

#include <QColor>
#include <QString>
#include <QWidget>
#include <vector>

namespace kaos::reactor {

struct ColorKeyframe {
    float  t{0.f};
    QColor color{Qt::white};
};

class ColorAutoLaneWidget : public QWidget {
    Q_OBJECT
public:
    explicit ColorAutoLaneWidget(const QString& label, QWidget* parent = nullptr);

    void   set_position(float t);
    QColor color_at(float t) const;

    const QString&                    label()     const { return label_; }
    const std::vector<ColorKeyframe>& keyframes() const { return keyframes_; }
    void  set_keyframes(std::vector<ColorKeyframe> kf);

signals:
    void lane_changed();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    static constexpr int kMarkerHalfW = 3;
    static constexpr int kHitRadius   = 6;

    QRect lane_rect() const;
    int   t_to_x(float t) const;
    float x_to_t(int x)   const;
    int   hit_test(QPoint pos) const;

    std::vector<ColorKeyframe> keyframes_;
    QString                    label_;
    float                      position_{0.f};
    int                        dragging_{-1};
};

} // namespace kaos::reactor
