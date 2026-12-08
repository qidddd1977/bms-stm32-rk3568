#include "trend_plot.h"
#include "presentation_types.h"
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <algorithm>
#include <cmath>

namespace bms
{
namespace
{
struct Scale
{
    double low = std::numeric_limits<double>::infinity();
    double high = -std::numeric_limits<double>::infinity();
    bool valid() const
    {
        return std::isfinite(low) && std::isfinite(high);
    }
    void add(double value)
    {
        if (std::isfinite(value))
        {
            low = std::min(low, value);
            high = std::max(high, value);
        }
    }
    void pad()
    {
        if (!valid())
        {
            return;
        }
        // 恒定曲线仍需一个非零纵轴范围，以免除零或看起来“没有数据”。
        const double margin =
            std::max((high - low) * 0.18, std::max(std::abs(high) * 0.002, 0.005));
        low -= margin;
        high += margin;
    }
};
} // namespace

// Designer 提升控件所需的默认构造接口，单位由 .ui 属性提供。
TrendPlot::TrendPlot(QWidget *parent) : TrendPlot(QStringLiteral("V"), QString(), parent)
{
}

TrendPlot::TrendPlot(const QString &leftUnit, const QString &rightUnit, QWidget *parent)
    : QWidget(parent), m_leftUnit(leftUnit), m_rightUnit(rightUnit)
{
    setMouseTracking(true);
    setAccessibleName(QStringLiteral("时间趋势图"));
}

void TrendPlot::setSeries(const QVector<PlotSeries> &series)
{
    m_series = series;
    update();
}
void TrendPlot::setTimeWindow(double end, int duration)
{
    m_endSeconds = end;
    m_duration = std::max(1, duration);
    update();
}
void TrendPlot::setEmptyText(const QString &text)
{
    m_emptyText = text;
    update();
}
void TrendPlot::setSeriesVisible(int index, bool visible)
{
    if (index >= 0 && index < m_series.size())
    {
        m_series[index].visible = visible;
        update();
    }
}
bool TrendPlot::seriesVisible(int index) const
{
    return index >= 0 && index < m_series.size() && m_series[index].visible;
}
QRectF TrendPlot::plotRect() const
{
    return QRectF(52, 18, std::max(1, width() - 100), std::max(1, height() - 47));
}

void TrendPlot::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QFont font = p.font();
    font.setPixelSize(12);
    p.setFont(font);
    const QRectF area = plotRect();
    Scale left, right;
    const double start = m_endSeconds - m_duration;
    bool hasVisibleData = false;
    for (const auto &series : m_series)
    {
        if (!series.visible)
        {
            continue;
        }
        for (const auto &point : series.points)
        {
            if (point.x() < start || point.x() > m_endSeconds || !std::isfinite(point.y()))
            {
                continue;
            }
            (series.rightAxis ? right : left).add(point.y());
            hasVisibleData = true;
        }
    }
    left.pad();
    right.pad();
    for (int tick = 0; tick <= 3; ++tick)
    {
        const double ratio = tick / 3.0;
        const double y = area.bottom() - ratio * area.height();
        p.setPen(QPen(QColor("#e6ecf4"), 1));
        p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        p.setPen(QColor("#65758c"));
        const int leftDecimals = left.valid() && left.high - left.low < 0.1 ? 3 : 2;
        if (left.valid())
        {
            p.drawText(QRectF(0, y - 8, 46, 17), Qt::AlignRight,
                       number(left.low + ratio * (left.high - left.low), leftDecimals));
        }
        if (right.valid())
        {
            p.drawText(QRectF(area.right() + 5, y - 8, 44, 17), Qt::AlignLeft,
                       number(right.low + ratio * (right.high - right.low), 1));
        }
        const double x = area.left() + ratio * area.width();
        p.drawText(QRectF(x - 28, area.bottom() + 8, 56, 18), Qt::AlignCenter,
                   tick == 3 ? QStringLiteral("现在")
                             : QString::number(-m_duration * (1 - ratio), 'f', 0) + "s");
    }
    p.setPen(QColor("#65758c"));
    p.drawText(QRectF(2, 0, 46, 17), Qt::AlignRight, m_leftUnit);
    p.drawText(QRectF(area.right() + 5, 0, 42, 17), Qt::AlignLeft, m_rightUnit);
    p.setPen(QPen(QColor("#b6c4d6"), 1));
    p.drawLine(area.bottomLeft(), area.bottomRight());
    p.drawLine(area.topLeft(), area.bottomLeft());
    if (!m_rightUnit.isEmpty())
    {
        p.drawLine(area.topRight(), area.bottomRight());
    }

    if (!hasVisibleData)
    {
        p.setPen(QColor("#65758c"));
        font.setPixelSize(15);
        p.setFont(font);
        p.drawText(area, Qt::AlignCenter, m_emptyText);
        return;
    }
    p.save();
    p.setClipRect(area.adjusted(-1, -1, 1, 1));
    for (const auto &series : m_series)
    {
        const Scale &scale = series.rightAxis ? right : left;
        if (!series.visible || !scale.valid())
        {
            continue;
        }
        QPainterPath path;
        bool connected = false;
        for (const auto &point : series.points)
        {
            if (!std::isfinite(point.y()))
            {
                connected = false;
                continue;
            }
            const QPointF screen(area.left() + (point.x() - start) / m_duration * area.width(),
                                 area.bottom() - (point.y() - scale.low) /
                                                     (scale.high - scale.low) * area.height());
            if (connected)
            {
                path.lineTo(screen);
            }
            else
            {
                path.moveTo(screen);
            }
            connected = true;
        }
        p.setPen(QPen(series.color, 1.8, series.penStyle));
        p.drawPath(path);
    }
    if (m_cursorX >= area.left() && m_cursorX <= area.right())
    {
        p.setPen(QPen(QColor("#a0aec0"), 1, Qt::DashLine));
        p.drawLine(QPointF(m_cursorX, area.top()), QPointF(m_cursorX, area.bottom()));
    }
    p.restore();
}

void TrendPlot::mouseMoveEvent(QMouseEvent *event)
{
    const QRectF area = plotRect();
    m_cursorX = event->pos().x();
    if (!area.contains(event->pos()))
    {
        QToolTip::hideText();
        update();
        return;
    }
    const double time =
        m_endSeconds - m_duration + (m_cursorX - area.left()) / area.width() * m_duration;
    QString text = QStringLiteral("距当前 %1 秒").arg(number(m_endSeconds - time, 1));
    bool found = false;
    for (const auto &series : m_series)
    {
        if (!series.visible || series.points.isEmpty())
        {
            continue;
        }
        const auto nearest = std::lower_bound(series.points.cbegin(), series.points.cend(), time,
                                              [](const QPointF &point, double t)
                                              {
                                                  return point.x() < t;
                                              });
        auto chosen = nearest;
        if (chosen == series.points.cend())
        {
            --chosen;
        }
        else if (chosen != series.points.cbegin() &&
                 std::abs((chosen - 1)->x() - time) < std::abs(chosen->x() - time))
        {
            --chosen;
        }
        if (std::abs(chosen->x() - time) > std::max(2.0, m_duration / 100.0) ||
            !std::isfinite(chosen->y()))
        {
            continue;
        }
        text += "\n" + series.name + ": " + number(chosen->y(), 3) + " " +
                (series.rightAxis ? m_rightUnit : m_leftUnit);
        found = true;
    }
    if (found)
    {
        QToolTip::showText(event->globalPos(), text, this);
    }
    else
    {
        QToolTip::hideText();
    }
    update();
}
void TrendPlot::leaveEvent(QEvent *)
{
    m_cursorX = -1;
    QToolTip::hideText();
    update();
}
} // namespace bms
