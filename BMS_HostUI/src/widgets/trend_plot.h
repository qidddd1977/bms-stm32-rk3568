#pragma once
#include <QColor>
#include <QPointF>
#include <QVector>
#include <QWidget>

namespace bms
{
struct PlotSeries
{
    QString name;
    QColor color;
    Qt::PenStyle penStyle = Qt::SolidLine;
    bool rightAxis = false;
    bool visible = true;
    QVector<QPointF> points;
};

// 仅负责展示。横轴是外部提供的秒数，不读取硬件、不计算电池业务指标。
class TrendPlot : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(QString leftUnit READ leftUnit WRITE setLeftUnit)
    Q_PROPERTY(QString rightUnit READ rightUnit WRITE setRightUnit)
    Q_PROPERTY(QString emptyText READ emptyText WRITE setEmptyText)
  public:
    explicit TrendPlot(QWidget *parent = nullptr);
    QString leftUnit() const
    {
        return m_leftUnit;
    }
    QString rightUnit() const
    {
        return m_rightUnit;
    }
    QString emptyText() const
    {
        return m_emptyText;
    }
    void setLeftUnit(const QString &unit)
    {
        m_leftUnit = unit;
        update();
    }
    void setRightUnit(const QString &unit)
    {
        m_rightUnit = unit;
        update();
    }
    explicit TrendPlot(const QString &leftUnit, const QString &rightUnit = {},
                       QWidget *parent = nullptr);
    void setSeries(const QVector<PlotSeries> &series);
    void setTimeWindow(double endingSeconds, int durationSeconds);
    void setSeriesVisible(int index, bool visible);
    bool seriesVisible(int index) const;
    void setEmptyText(const QString &text);
    int seriesCount() const
    {
        return m_series.size();
    }

  protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *) override;

  private:
    QRectF plotRect() const;
    QVector<PlotSeries> m_series;
    QString m_leftUnit;
    QString m_rightUnit;
    QString m_emptyText = QStringLiteral("等待曲线数据");
    double m_endSeconds = 0.0;
    int m_duration = 300;
    double m_cursorX = -1.0;
};
} // namespace bms
