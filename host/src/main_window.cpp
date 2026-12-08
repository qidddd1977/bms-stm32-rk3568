#include "main_window.h"
#include "pages/alarms_page.h"
#include "pages/health_page.h"
#include "pages/overview_page.h"
#include "pages/settings_page.h"
#include "pages/trends_page.h"
#include "ui_main_window.h"
#include "widgets/view_helpers.h"
#include <QButtonGroup>
#include <QThread>

namespace bms
{
namespace
{
const QStringList Titles{"电池总览", "曲线与均衡", "电量与健康", "保护与告警", "系统设置"};
const std::array<ui::Icon, 5> Icons{
    {ui::Icon::Battery, ui::Icon::Trend, ui::Icon::Heart, ui::Icon::Alert, ui::Icon::Settings}};
} // namespace

// 静态界面完全由 uic 从 main_window.ui 生成，构造函数只负责初始化调用。
MainWindow::MainWindow(QWidget *parent) : QWidget(parent), m_form(new Ui::MainWindow)
{
    m_form->setupUi(this);
    initializeViews();
    connectNavigation();
    connectRequests();
    setCurrentPage(0);
    updatePresentation();
}

MainWindow::~MainWindow()
{
    // Ui 辅助对象不拥有控件；控件由 QWidget 父子关系统一释放。
    delete m_form;
}

void MainWindow::initializeViews()
{
    m_title = m_form->pageTitle;
    m_status = m_form->globalDataStatus;
    m_pageIcon = m_form->pageIcon;
    m_pages = m_form->pageStack;
    m_navigation = {{m_form->navOverview, m_form->navTrends, m_form->navHealth, m_form->navAlarms,
                     m_form->navSettings}};
    m_overview = new OverviewPage(m_form->overviewPage);
    m_trends = new TrendsPage(m_form->trendsPage);
    m_health = new HealthPage(m_form->healthPage);
    m_alarms = new AlarmsPage(m_form->alarmsPage);
    m_settings = new SettingsPage(m_form->settingsPage);
}

void MainWindow::connectNavigation()
{
    auto *group = new QButtonGroup(this);
    for (int index = 0; index < static_cast<int>(m_navigation.size()); ++index)
    {
        group->addButton(m_navigation[index], index);
        connect(m_navigation[index], &QPushButton::clicked, this,
                [this, index]
                {
                    setCurrentPage(index);
                });
    }
}

void MainWindow::connectRequests()
{
    connect(m_overview, &OverviewPage::chargeRequested, this, &MainWindow::chargeRequested);
    connect(m_overview, &OverviewPage::dischargeRequested, this, &MainWindow::dischargeRequested);
    connect(m_overview, &OverviewPage::settingsRequested, this,
            [this]
            {
                setCurrentPage(4);
            });
    connect(m_settings, &SettingsPage::recoveryConfigRequested, this,
            &MainWindow::recoveryConfigRequested);
    // UI 请求只向外转发，通信与电池业务逻辑不在窗口中实现。
    connect(m_trends, &TrendsPage::balanceStartRequested, this, &MainWindow::balanceStartRequested);
    connect(m_trends, &TrendsPage::balanceStopRequested, this, &MainWindow::balanceStopRequested);
    connect(m_alarms, &AlarmsPage::faultResetRequested, this, &MainWindow::faultResetRequested);
    connect(m_settings, &SettingsPage::connectionRequested, this, &MainWindow::connectionRequested);
    connect(m_settings, &SettingsPage::disconnectionRequested, this,
            &MainWindow::disconnectionRequested);
}

int MainWindow::currentPage() const
{
    return m_pages->currentIndex();
}
void MainWindow::setCurrentPage(int index)
{
    if (index < 0 || index >= m_pages->count())
    {
        return;
    }
    m_pages->setCurrentIndex(index);
    m_navigation[index]->setChecked(true);
    m_title->setText(Titles[index]);
    m_pageIcon->setPixmap(
        ui::icon(Icons[index]).pixmap(m_pageIcon->size(), QIcon::Normal, QIcon::On));
}

void MainWindow::applySnapshot(const Snapshot &snapshot)
{
    // 所有 QWidget 更新都必须在 GUI 线程。未来跨线程采集使用 queued connection。
    Q_ASSERT(QThread::currentThread() == thread());
    m_snapshot = snapshot;
    updatePresentation();
}
void MainWindow::setCapabilities(const Capabilities &capabilities)
{
    m_capabilities = capabilities;
    updatePresentation();
}
void MainWindow::applyControlStatus(const ControlStatus &status)
{
    m_control = status;
    updatePresentation();
}
void MainWindow::appendSample(const TrendSample &sample)
{
    m_trends->appendSample(sample);
}
void MainWindow::applyCommunicationStatus(const CommunicationStatus &status)
{
    m_communication = status;
    updatePresentation();
}
void MainWindow::appendHealthSample(double seconds, double soc, double soh)
{
    m_health->appendSample(seconds, soc, soh);
}
void MainWindow::setHealthHistory(const QVector<QPointF> &soc, const QVector<QPointF> &soh)
{
    m_health->setHistory(soc, soh);
}
void MainWindow::setAlarmHistory(const QVector<AlarmRecord> &records)
{
    m_alarms->setHistory(records);
}

void MainWindow::updatePresentation()
{
    switch (m_snapshot.quality)
    {
    case DataQuality::Fresh:
        m_status->setText("○ 数据已更新");
        ui::setRole(m_status, "muted");
        break;
    case DataQuality::Stale:
        m_status->setText("○ 数据超时");
        ui::setRole(m_status, "warning");
        break;
    case DataQuality::Disconnected:
        m_status->setText("○ 连接已断开");
        ui::setRole(m_status, "warning");
        break;
    case DataQuality::Preview:
        m_status->setText("○ 演示数据 · 非实测");
        ui::setRole(m_status, "warning");
        break;
    default:
        m_status->setText(m_communication.connected ? "○ CAN 已连接 · 等待电池数据" : "○ 等待数据");
        ui::setRole(m_status, "muted");
        break;
    }
    m_overview->applySnapshot(m_snapshot, m_capabilities);
    m_overview->applyControlStatus(m_control, m_snapshot.quality == DataQuality::Fresh);
    m_settings->applyControlStatus(m_control);
    m_trends->applySnapshot(m_snapshot, m_capabilities);
    m_health->applySnapshot(m_snapshot, m_capabilities);
    m_alarms->applySnapshot(m_snapshot, m_capabilities);
    m_settings->applySnapshot(m_snapshot, m_capabilities);
    if (m_communication.available)
    {
        m_settings->applyCommunicationStatus(m_communication);
    }
}
} // namespace bms
