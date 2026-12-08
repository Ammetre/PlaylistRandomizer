#include "playlist_table.h"
#include <QDrag>
#include <QDropEvent>
#include <QMimeData>
#include <QStyledItemDelegate>
#include <QPainter>

namespace {
class HistoryColorDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override {
        auto colors = option;
        const bool selected = colors.state & QStyle::State_Selected;
        colors.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus);
        QStyledItemDelegate::paint(painter, colors, index);
        if (selected) {
            painter->save();
            painter->setPen(QPen(option.palette.color(QPalette::Text), 2));
            painter->drawRect(option.rect.adjusted(1, 1, -1, -1));
            painter->restore();
        }
    }
};
}

PlaylistTable::PlaylistTable(QWidget *parent) : QTableWidget(parent) {
    // Selection outlines rows instead of hiding eligibility/initial-age colors.
    setItemDelegate(new HistoryColorDelegate(this));
}

void PlaylistTable::startDrag(Qt::DropActions) {
    if (currentRow() < 0 || !item(currentRow(), 0)) return;
    auto *mime = model()->mimeData(selectionModel()->selectedIndexes());
    mime->setData("application/x-shuffler-track", item(currentRow(), 0)->data(Qt::UserRole).toString().toUtf8());
    QDrag drag(this);
    drag.setMimeData(mime);
    // Do not let the default item-view implementation delete source cells.
    drag.exec(Qt::MoveAction);
}

void PlaylistTable::dropEvent(QDropEvent *event) {
    if (event->source() != this || !event->mimeData()->hasFormat("application/x-shuffler-track")) {
        event->ignore();
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QPoint point = event->position().toPoint();
#else
    const QPoint point = event->pos();
#endif
    int insertion = rowAt(point.y());
    if (insertion < 0) insertion = rowCount();
    else if (dropIndicatorPosition() == BelowItem) ++insertion;
    const auto path = QString::fromUtf8(event->mimeData()->data("application/x-shuffler-track")).toStdString();
    if (moveRequested) moveRequested(path, insertion);
    event->setDropAction(Qt::MoveAction);
    event->accept();
}
