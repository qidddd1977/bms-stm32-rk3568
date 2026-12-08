#pragma once
#include "presentation_types.h"
#include "widgets/trend_plot.h"
#include <QLabel>

namespace bms
{
class HealthPage : public QObject
{
  public:
    explicit HealthPage(QWidget *view);
    void applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities);
    // 仅缓存后端给出的估算结果，不在 UI 中计算 SOC/SOH。
    void appendSample(double seconds, double soc, double soh);
    void setHistory(const QVector<QPointF> &soc, const QVector<QPointF> &soh);

  private:
    void bindWidgets(QWidget *view);
    void connectSignals(QWidget *view);
    void refreshHistory();
    QLabel *m_soc;
    QLabel *m_soh;
    QLabel *m_socHint;
    QLabel *m_sohHint;
    TrendPlot *m_history;
    bool m_showSoc = true;
    QVector<QPointF> m_socHistory;
    QVector<QPointF> m_sohHistory;
};
} // namespace bms
