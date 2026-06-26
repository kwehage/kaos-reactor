#include "kaos/reactor/reorderable_effect_list.h"

#include <QApplication>
#include <QCheckBox>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>

#include <unordered_map>

namespace kaos::reactor {

namespace {

class CheckboxDragFilter : public QObject {
public:
    CheckboxDragFilter(QWidget* wrapper, ReorderableEffectList* list, QObject* parent)
        : QObject(parent), wrapper_(wrapper), list_(list) {}

protected:
    bool eventFilter(QObject* obj, QEvent* event) override {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                press_pos_ = me->globalPosition().toPoint();
                pressed_ = true;
            }
            return false;
        }
        if (event->type() == QEvent::MouseMove && pressed_) {
            auto* me = static_cast<QMouseEvent*>(event);
            if ((me->globalPosition().toPoint() - press_pos_).manhattanLength()
                    >= QApplication::startDragDistance()) {
                pressed_ = false;
                if (auto* cb = qobject_cast<QCheckBox*>(obj))
                    cb->setDown(false);
                list_->begin_drag(wrapper_);
                return true;
            }
        }
        if (event->type() == QEvent::MouseButtonRelease)
            pressed_ = false;
        return false;
    }

private:
    QWidget* wrapper_;
    ReorderableEffectList* list_;
    QPoint press_pos_;
    bool pressed_{false};
};

} // namespace

ReorderableEffectList::ReorderableEffectList(QWidget* parent)
    : QWidget(parent) {
    layout_ = new QVBoxLayout(this);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(0);
}

void ReorderableEffectList::add_panel(QWidget* panel, int effect_index) {
    auto* wrapper = new QWidget(this);
    wrapper->setProperty("fx_index", effect_index);
    auto* vl = new QVBoxLayout(wrapper);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(0);
    vl->addWidget(panel);
    layout_->addWidget(wrapper);

    auto* filter = new CheckboxDragFilter(wrapper, this, wrapper);
    auto* panel_layout = qobject_cast<QVBoxLayout*>(panel->layout());
    if (panel_layout && panel_layout->count() > 0) {
        if (auto* cb = qobject_cast<QCheckBox*>(panel_layout->itemAt(0)->widget()))
            cb->installEventFilter(filter);
    }
}

std::vector<int> ReorderableEffectList::order() const {
    std::vector<int> result;
    for (int i = 0; i < layout_->count(); i++) {
        auto* w = layout_->itemAt(i)->widget();
        if (w) result.push_back(w->property("fx_index").toInt());
    }
    return result;
}

void ReorderableEffectList::begin_drag(QWidget* wrapper) {
    dragging_ = wrapper;
    grabMouse(Qt::ClosedHandCursor);
}

int ReorderableEffectList::drop_index_at(const QPoint& pos) const {
    for (int i = 0; i < layout_->count(); i++) {
        auto* w = layout_->itemAt(i)->widget();
        if (!w) continue;
        if (pos.y() < w->geometry().center().y())
            return i;
    }
    return layout_->count();
}

void ReorderableEffectList::mouseMoveEvent(QMouseEvent* e) {
    if (!dragging_) { QWidget::mouseMoveEvent(e); return; }
    int idx = drop_index_at(e->pos());
    if (idx != drop_indicator_) {
        drop_indicator_ = idx;
        update();
    }
}

void ReorderableEffectList::mouseReleaseEvent(QMouseEvent* e) {
    if (!dragging_) { QWidget::mouseReleaseEvent(e); return; }

    releaseMouse();
    drop_indicator_ = -1;

    int target = drop_index_at(e->pos());
    int old_pos = layout_->indexOf(dragging_);
    QWidget* w = dragging_;
    dragging_ = nullptr;

    if (old_pos < 0) { update(); return; }
    if (target > old_pos) target--;
    if (target == old_pos) { update(); return; }

    layout_->removeWidget(w);
    layout_->insertWidget(target, w);
    update();
    emit order_changed();
}

void ReorderableEffectList::paintEvent(QPaintEvent* e) {
    QWidget::paintEvent(e);
    if (drop_indicator_ < 0) return;

    QPainter p(this);
    p.setPen(QPen(QColor(0x55, 0x99, 0xff), 2));

    int y;
    if (drop_indicator_ < layout_->count()) {
        auto* w = layout_->itemAt(drop_indicator_)->widget();
        y = w ? w->geometry().top() : 0;
    } else if (layout_->count() > 0) {
        auto* w = layout_->itemAt(layout_->count() - 1)->widget();
        y = w ? w->geometry().bottom() : height();
    } else {
        y = 0;
    }

    p.drawLine(0, y, width(), y);
}

void ReorderableEffectList::set_order(const std::vector<int>& new_order) {
    std::unordered_map<int, QWidget*> by_fx;
    QList<QWidget*> widgets;
    for (int i = 0; i < layout_->count(); i++) {
        auto* w = layout_->itemAt(i)->widget();
        if (w) {
            by_fx[w->property("fx_index").toInt()] = w;
            widgets.append(w);
        }
    }

    for (auto* w : widgets)
        layout_->removeWidget(w);

    for (int fx : new_order) {
        auto it = by_fx.find(fx);
        if (it != by_fx.end()) {
            layout_->addWidget(it->second);
            by_fx.erase(it);
        }
    }

    for (auto& [_, w] : by_fx)
        layout_->addWidget(w);

    emit order_changed();
}

} // namespace kaos::reactor
