#include "view_helpers.h"
#include "presentation_types.h"
#include <QPainter>
#include <QPainterPath>
#include <QStyle>

namespace bms::ui
{
namespace
{
QPixmap drawIcon(Icon kind, const QColor &color)
{
    // 使用矢量路径生成高 DPI 图标，无外部图片文件或 Qt SVG 插件依赖。
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    pixmap.setDevicePixelRatio(2.0);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath path;
    switch (kind)
    {
    case Icon::Home:
        path.moveTo(4, 14);
        path.lineTo(16, 4);
        path.lineTo(28, 14);
        path.lineTo(28, 28);
        path.lineTo(20, 28);
        path.lineTo(20, 20);
        path.lineTo(12, 20);
        path.lineTo(12, 28);
        path.lineTo(4, 28);
        path.closeSubpath();
        break;
    case Icon::Cells:
        for (int x : {3, 13, 23})
        {
            p.drawRoundedRect(QRectF(x, 7, 7, 21), 1.5, 1.5);
            p.drawLine(x + 2, 4, x + 5, 4);
        }
        break;
    case Icon::Heart:
        path.moveTo(16, 29);
        path.cubicTo(-5, 14, 3, -1, 16, 9);
        path.cubicTo(29, -1, 37, 14, 16, 29);
        p.drawPath(path);
        path = QPainterPath();
        path.moveTo(7, 17);
        path.lineTo(12, 17);
        path.lineTo(15, 12);
        path.lineTo(18, 22);
        path.lineTo(21, 17);
        path.lineTo(26, 17);
        break;
    case Icon::Alert:
        path.moveTo(16, 3);
        path.lineTo(30, 28);
        path.lineTo(2, 28);
        path.closeSubpath();
        p.drawLine(16, 11, 16, 19);
        p.drawPoint(16, 24);
        break;
    case Icon::Settings:
        p.drawEllipse(QPointF(16, 16), 9, 9);
        p.drawEllipse(QPointF(16, 16), 3.5, 3.5);
        for (int i = 0; i < 8; ++i)
        {
            p.save();
            p.translate(16, 16);
            p.rotate(i * 45);
            p.drawLine(0, -9, 0, -13);
            p.restore();
        }
        break;
    case Icon::Battery:
        p.drawRoundedRect(QRectF(3, 9, 26, 20), 2, 2);
        p.drawLine(9, 5, 12, 5);
        p.drawLine(21, 5, 24, 5);
        path.moveTo(18, 13);
        path.lineTo(13, 20);
        path.lineTo(18, 20);
        path.lineTo(15, 25);
        break;
    case Icon::Trend:
        path.moveTo(4, 4);
        path.lineTo(4, 28);
        path.lineTo(29, 28);
        p.drawPath(path);
        path = QPainterPath();
        path.moveTo(8, 21);
        path.lineTo(14, 14);
        path.lineTo(20, 17);
        path.lineTo(28, 7);
        break;
    }
    p.drawPath(path);
    return pixmap;
}
} // namespace

QIcon icon(Icon kind)
{
    QIcon result;
    result.addPixmap(drawIcon(kind, QColor("#16263d")), QIcon::Normal, QIcon::Off);
    result.addPixmap(drawIcon(kind, QColor("#315ddb")), QIcon::Normal, QIcon::On);
    return result;
}

void setRole(QLabel *widget, const char *role)
{
    widget->setProperty("role", role);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

void value(QLabel *widget, double reading, const QString &unit, int decimals)
{
    widget->setText(number(reading, decimals) + (unit.isEmpty() ? QString() : " " + unit));
}

} // namespace bms::ui
