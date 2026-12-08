#pragma once
#include "presentation_types.h"
#include "widgets/view_helpers.h"
#include <QPushButton>
#include <QWidget>

namespace bms
{
class OverviewPage : public QObject
{
    Q_OBJECT
  public:
    explicit OverviewPage(QWidget *view);
    void applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities);

    void applyControlStatus(const ControlStatus &status, bool live);
  signals:
    void chargeRequested(bool enabled);
    void dischargeRequested(bool enabled);
    void settingsRequested();

  private:
    void bindWidgets(QWidget *view);
    void connectSignals(QWidget *view);
    QLabel *m_voltage;
    QLabel *m_current;
    QLabel *m_temperature;
    std::array<QLabel *, CellCount> m_cells;
    QLabel *m_minimum;
    QLabel *m_maximum;
    QLabel *m_delta;
    ControlStatus m_control;
    QLabel *m_chargeState;
    QLabel *m_dischargeState;
    QLabel *m_automatic;
    QLabel *m_commandHint;
    QPushButton *m_chargeButton;
    QPushButton *m_dischargeButton;
    QLabel *m_runState;
    QLabel *m_faultState;
};
} // namespace bms
