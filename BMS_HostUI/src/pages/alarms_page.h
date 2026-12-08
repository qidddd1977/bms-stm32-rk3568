#pragma once
#include "presentation_types.h"
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>

namespace bms
{
class AlarmsPage : public QObject
{
    Q_OBJECT
  public:
    explicit AlarmsPage(QWidget *view);
    void applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities);
    void setHistory(const QVector<AlarmRecord> &records);
  signals:
    void faultResetRequested();

  private:
    void bindWidgets(QWidget *view);
    void connectSignals(QWidget *view);
    void showDetail(int group);
    Snapshot m_snapshot;
    int m_selectedGroup = -1;
    std::array<QLabel *, 4> m_states;
    QLabel *m_detail;
    QPushButton *m_reset;
    QStackedWidget *m_stack;
    QTableWidget *m_history;
    QLabel *m_historyHint;
};
} // namespace bms
