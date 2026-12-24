#pragma once

#include <QIconEngine>

namespace coreliquid {

/// An icon that is painted anew each time, in the current colours. It only needs a paint()
/// and a clone().
class PaintedIconEngine : public QIconEngine {
public:
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override;
};

} // namespace coreliquid
