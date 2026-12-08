#pragma once
#include "presentation_types.h"
#include "widgets/trend_plot.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>

namespace bms
{
class TrendsPage : public QObject
{
    Q_OBJECT
  public:
    explicit TrendsPage(QWidget *view);
    void applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities);
    bool appendSample(const TrendSample &sample);
    void clearSamples();
    void setPaused(bool paused);
    bool paused() const
    {
        return m_paused;
    }
    int sampleCount() const
    {
        return m_samples.size();
    }
    double displayedEnd() const
    {
        return m_displayedEnd;
    }
    QWidget *view() const
    {
        return m_view;
    }
    TrendPlot *cellPlot() const
    {
        return m_cells;
    }
  signals:
    void balanceStartRequested(const bms::BalanceRequest &request);
    void balanceStopRequested();

  private:
    void bindWidgets(QWidget *view);
    void connectSignals(QWidget *view);
    void refreshPlots();
    void updateStartAvailability();
    QWidget *m_view;
    bool m_allowBalance = false;
    bool m_balanceArmed = false;
    int m_windowSeconds = 300;
    bool m_paused = false;
    double m_displayedEnd = 0.0;
    QVector<TrendSample> m_samples;
    TrendPlot *m_pack;
    TrendPlot *m_cells;
    std::array<bool, 2> m_packVisible{{true, true}};
    std::array<bool, CellCount> m_cellVisible{{true, true, true, true, true}};
    QPushButton *m_pause;
    QLabel *m_balanceHint;
    QDoubleSpinBox *m_delta;
    QDoubleSpinBox *m_startVoltage;
    QComboBox *m_mode;
    std::array<QCheckBox *, CellCount> m_channels;
    QPushButton *m_start;
    QPushButton *m_stop;
};
} // namespace bms
