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
    QWidget* panel_for(int effect_index) const;   // as given to add_panel (null: none)
    std::vector<int> order() const;
    void set_order(const std::vector<int>& new_order);

    // Lets the panel for `effect_index` also be dropped into `peer`, and back.
    void share_panel(int effect_index, ReorderableEffectList* peer);
    void move_panel_to(int effect_index, ReorderableEffectList* dest);

    void begin_drag(QWidget* wrapper);

signals:
    void order_changed();

protected:
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void paintEvent(QPaintEvent* e) override;

private:
    int drop_index_at(const QPoint& pos) const;
    QWidget* wrapper_for(int effect_index) const;
    ReorderableEffectList* drop_list_at(const QPoint& pos);
    void set_drop_indicator(int idx);
    ReorderableEffectList* peer_{nullptr};
    std::vector<int> shared_fx_;
    QVBoxLayout* layout_;
    QWidget* dragging_{nullptr};
    int drop_indicator_{-1};
};

} // namespace kaos::reactor
