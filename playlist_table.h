#pragma once
#include <QTableWidget>
#include <functional>
#include <string>

// Small Qt table extension that reports a completed internal row move to the
// caller instead of maintaining playlist state itself.
class PlaylistTable : public QTableWidget {
public:
    explicit PlaylistTable(QWidget *parent = nullptr);
    std::function<void(const std::string &, int)> moveRequested;

protected:
    void startDrag(Qt::DropActions) override;

    void dropEvent(QDropEvent *event) override;
};
