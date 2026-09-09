#include "ui/MainWindow.h"

#include "core/Protocol.h"

#include <QLabel>

namespace coreliquid {

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("CoreLiquid"));
    resize(520, 360);

    auto *placeholder = new QLabel(
        tr("Scaffold only - no driver connection yet.\n\nSocket: %1").arg(socketPath()),
        this);
    placeholder->setAlignment(Qt::AlignCenter);
    placeholder->setTextInteractionFlags(Qt::TextSelectableByMouse);
    setCentralWidget(placeholder);
}

}  // namespace coreliquid
