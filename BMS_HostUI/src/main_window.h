#pragma once
#include "presentation_types.h"
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>

namespace Ui
{
class MainWindow;
}

namespace bms
{
class OverviewPage;
class TrendsPage;
class HealthPage;
class AlarmsPage;
class SettingsPage;

// 应用外壳仅承担导航与展示数据分发；未来控制器通过信号/槽与它连接。
class MainWindow : public QWidget
{
    Q_OBJECT
  public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    int currentPage() const;
    void setCurrentPage(int index);
    TrendsPage *trendsPage() const
    {
        return m_trends;
    }
  public slots:
    void applySnapshot(const bms::Snapshot &snapshot);
    void setCapabilities(const bms::Capabilities &capabilities);
    void applyCommunicationStatus(const bms::CommunicationStatus &status);
    void applyControlStatus(const bms::ControlStatus &status);
    void appendSample(const bms::TrendSample &sample);
    void appendHealthSample(double seconds, double soc, double soh);
    void setHealthHistory(const QVector<QPointF> &soc, const QVector<QPointF> &soh);
    void setAlarmHistory(const QVector<bms::AlarmRecord> &records);
  signals:
    void chargeRequested(bool enabled);
    void dischargeRequested(bool enabled);
    void recoveryConfigRequested(const bms::RecoveryConfig &config);
    void balanceStartRequested(const bms::BalanceRequest &request);
    void balanceStopRequested();
    void faultResetRequested();
    void connectionRequested(const bms::ConnectionRequest &request);
    void disconnectionRequested();

  private:
    void initializeViews();
    void connectNavigation();
    void connectRequests();
    Ui::MainWindow *m_form;
    void updatePresentation();
    ControlStatus m_control;
    Snapshot m_snapshot;
    Capabilities m_capabilities;
    CommunicationStatus m_communication;
    QLabel *m_title;
    QLabel *m_status;
    QLabel *m_pageIcon;
    QStackedWidget *m_pages;
    std::array<QPushButton *, 5> m_navigation;
    OverviewPage *m_overview;
    TrendsPage *m_trends;
    HealthPage *m_health;
    AlarmsPage *m_alarms;
    SettingsPage *m_settings;
};
} // namespace bms
Q_DECLARE_METATYPE(bms::Capabilities)
