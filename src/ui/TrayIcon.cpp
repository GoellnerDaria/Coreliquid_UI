#include "ui/TrayIcon.h"

#include "ui/Theme.h"

#include <QPainter>
#include <QPainterPath>

namespace coreliquid {

namespace {

    void paintSign(QPainter &painter, const QColor &fill, const QColor &mark)
    {
        // On a grid of 16 by 16, in the lower right corner
        const QPolygonF triangle { { 10, 6.2 }, { 15.2, 15.2 }, { 4.8, 15.2 } };

        // A gap in the icon keeps the two apart where their colours are close
        painter.setCompositionMode(QPainter::CompositionMode_Clear);
        painter.setPen(QPen(Qt::black, 3.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::black);
        painter.drawPolygon(triangle);

        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        painter.setPen(QPen(fill, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(fill);
        painter.drawPolygon(triangle);

        painter.setPen(Qt::NoPen);
        painter.setBrush(mark);
        painter.drawRect(QRectF(9.1, 8, 1.8, 4));
        painter.drawRect(QRectF(9.1, 13, 1.8, 1.8));
    }

} // namespace

QIcon trayProblemIcon(const QIcon &app, Severity severity)
{
    const bool warning = severity == Severity::Warning;
    const QColor fill = warning ? darkColors().warning : lightColors().urgentFill;
    const QColor mark = warning ? darkColors().warningFill : lightColors().onUrgent;

    QIcon icon;
    for (int size : { 16, 22, 24, 32, 44, 48, 64 }) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        app.paint(&painter, pixmap.rect());
        painter.scale(size / 16.0, size / 16.0);
        paintSign(painter, fill, mark);
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

} // namespace coreliquid
