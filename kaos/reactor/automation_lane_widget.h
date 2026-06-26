#pragma once

#include "kaos/reactor/automation_lane.h"

#include <QWidget>
#include <QString>

namespace kaos::reactor {

class AutomationLaneWidget : public QWidget {
    Q_OBJECT
public:
    explicit AutomationLaneWidget(const QString& label, QWidget* parent = nullptr);

    void  set_position(float t);
    float value_at(float t) const { return lane_.evaluate(t); }

    const std::vector<ControlPoint>& points() const { return lane_.points(); }
    void set_points(std::vector<ControlPoint> pts);
    const QString& label() const { return label_; }

signals:
    void lane_changed();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    static constexpr int kPointRadius = 5;

    int          hit_test(QPoint pos) const;
    QPointF      point_to_pixel(const ControlPoint& cp) const;
    ControlPoint pixel_to_point(QPoint px) const;
    QRect        lane_rect() const;

    AutomationLane lane_;
    QString        label_;
    float          position_{0.f};
    int            dragging_{-1};
};

} // namespace kaos::reactor
