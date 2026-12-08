#include "alarms_page.h"
#include "widgets/view_helpers.h"
#include <QButtonGroup>
#include <QHeaderView>
#include <algorithm>

namespace bms
{
namespace
{
const QStringList Names{"单体电压保护", "电流保护", "温度保护", "采集与传感器"};
const QStringList Descriptions{"过压 / 欠压", "充电过流 / 放电过流 / 短路", "充放电高温 / 低温",
                               "传感器 / 采集芯片异常"};
} // namespace

// view 是 Designer 创建的页面；控制器不创建或持有静态布局。
AlarmsPage::AlarmsPage(QWidget *view) : QObject(view)
{
    bindWidgets(view);
    connectSignals(view);
    applySnapshot(Snapshot{}, Capabilities{});
}

// 按 .ui 中的对象名绑定控件；若重命名，应同步更新这里的绑定。
void AlarmsPage::bindWidgets(QWidget *view)
{
    m_stack = ui::requireWidget<QStackedWidget>(view, "alarmStack");
    m_detail = ui::requireWidget<QLabel>(view, "alarmDetail");
    m_reset = ui::requireWidget<QPushButton>(view, "resetFault");
    m_history = ui::requireWidget<QTableWidget>(view, "alarmHistoryTable");
    m_historyHint = ui::requireWidget<QLabel>(view, "alarmHistoryHint");

    for (int index = 0; index < 4; ++index)
    {
        m_states[index] =
            ui::requireWidget<QLabel>(view, QStringLiteral("alarmState%1").arg(index + 1));
    }
}

void AlarmsPage::connectSignals(QWidget *view)
{

    auto *group = new QButtonGroup(this);
    auto *current = ui::requireWidget<QPushButton>(view, "currentAlarmsTab");
    auto *history = ui::requireWidget<QPushButton>(view, "alarmHistoryTab");
    group->addButton(current);
    group->addButton(history);
    connect(current, &QPushButton::clicked, this,
            [this]
            {
                m_stack->setCurrentIndex(0);
            });
    connect(history, &QPushButton::clicked, this,
            [this]
            {
                m_stack->setCurrentIndex(1);
            });
    for (int index = 0; index < 4; ++index)
    {
        auto *button =
            ui::requireWidget<QPushButton>(view, QStringLiteral("alarmGroup%1").arg(index + 1));
        connect(button, &QPushButton::clicked, this,
                [this, index]
                {
                    showDetail(index);
                });
    }
    connect(m_reset, &QPushButton::clicked, this, &AlarmsPage::faultResetRequested);
    // 表格交互行为属于视图配置；列标题和静态结构由 .ui 管理。
    m_history->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_history->verticalHeader()->hide();
}

// snapshot 为外部展示快照（V、A、°C、%）；只更新界面，不推导电池业务状态。
void AlarmsPage::applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities)
{
    m_snapshot = snapshot;
    for (int i = 0; i < 4; ++i)
    {
        const auto state =
            readable(snapshot.quality) ? snapshot.faultGroups[i] : FaultState::Unknown;
        m_states[i]->setText(state == FaultState::Unknown  ? "○ 等待数据"
                             : state == FaultState::Active ? "● 告警"
                                                           : "○ 未触发");
        ui::setRole(m_states[i], state == FaultState::Active ? "danger" : "muted");
    }
    m_reset->setEnabled(capabilities.faultReset && snapshot.quality == DataQuality::Fresh);
    if (m_selectedGroup >= 0)
    {
        showDetail(m_selectedGroup);
    }
    else
    {
        m_detail->setText(readable(snapshot.quality) ? "点击左侧分类查看状态"
                                                     : "等待告警信息\n\n收到数据后显示故障详情");
    }
}

void AlarmsPage::showDetail(int group)
{
    m_selectedGroup = group; // 刷新快照时保留用户选中的分类。
    const auto state =
        readable(m_snapshot.quality) ? m_snapshot.faultGroups[group] : FaultState::Unknown;
    m_detail->setText(Names[group] + "\n\n" + Descriptions[group] + "\n\n" +
                      (state == FaultState::Unknown  ? "等待有效保护状态"
                       : state == FaultState::Active ? "设备报告该组存在告警"
                                                     : "设备报告该组未触发"));
}

void AlarmsPage::setHistory(const QVector<AlarmRecord> &records)
{
    // 历史只展示外部记录，不创建虚构的故障时间或复位成功结果。
    m_history->setRowCount(std::min(static_cast<int>(records.size()), 1000));
    for (int row = 0; row < m_history->rowCount(); ++row)
    {
        const auto &record = records[row];
        const QStringList columns{record.time, record.category, record.description, record.state};
        for (int col = 0; col < columns.size(); ++col)
        {
            m_history->setItem(row, col, new QTableWidgetItem(columns[col]));
        }
    }
    m_historyHint->setVisible(records.isEmpty());
}
} // namespace bms
