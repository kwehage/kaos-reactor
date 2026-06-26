#pragma once

#include <QWidget>
#include <vector>

QT_FORWARD_DECLARE_CLASS(QVBoxLayout)

namespace kaos::reactor {

class ReorderableEffectList : public QWidget {
    Q_OBJECT
public:
    explicit ReorderableEffectList(QWidget* parent = nullptr);
    void add_panel(QWidget* panel, int effect_index);
    std::vector<int> order() const;
    void set_order(const std::vector<int>& new_order);

    void begin_drag(QWidget* wrapper);

signals:
    void order_changed();

protected:
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void paintEvent(QPaintEvent* e) override;

private:
    int drop_index_at(const QPoint& pos) const;
    QVBoxLayout* layout_;
    QWidget* dragging_{nullptr};
    int drop_indicator_{-1};
};

} // namespace kaos::reactor
