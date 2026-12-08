#include "overview_page.h"

namespace bms
{
// view 是 Designer 创建的页面；控制器不创建或持有静态布局。
OverviewPage::OverviewPage(QWidget *view) : QObject(view)
{
    bindWidgets(view);
    connectSignals(view);
    applySnapshot(Snapshot{}, Capabilities{});
}

// 按 .ui 中的对象名绑定控件；若重命名，应同步更新这里的绑定。
void OverviewPage::bindWidgets(QWidget *view)
{
    m_voltage = ui::requireWidget<QLabel>(view, "packVoltageValue");
    m_current = ui::requireWidget<QLabel>(view, "packCurrentValue");
    m_temperature = ui::requireWidget<QLabel>(view, "temperatureValue");
    m_minimum = ui::requireWidget<QLabel>(view, "voltageMinimum");
    m_maximum = ui::requireWidget<QLabel>(view, "voltageMaximum");
    m_delta = ui::requireWidget<QLabel>(view, "voltageDelta");
    m_chargeState = ui::requireWidget<QLabel>(view, "chargeState");
    m_dischargeState = ui::requireWidget<QLabel>(view, "dischargeState");
    m_automatic = ui::requireWidget<QLabel>(view, "automaticOverview");
    m_commandHint = ui::requireWidget<QLabel>(view, "powerCommandHint");
    m_chargeButton = ui::requireWidget<QPushButton>(view, "chargeButton");
    m_dischargeButton = ui::requireWidget<QPushButton>(view, "dischargeButton");
    m_runState = ui::requireWidget<QLabel>(view, "runStateValue");
    m_faultState = ui::requireWidget<QLabel>(view, "faultStateValue");

    for (int index = 0; index < CellCount; ++index)
    {
        m_cells[index] =
            ui::requireWidget<QLabel>(view, QStringLiteral("cellVoltage%1").arg(index + 1));
    }
}

void OverviewPage::connectSignals(QWidget *view)
{
    connect(m_chargeButton, &QPushButton::clicked, this,
            [this]
            {
                emit chargeRequested(!m_control.chargeEnabled);
            });
    connect(m_dischargeButton, &QPushButton::clicked, this,
            [this]
            {
                emit dischargeRequested(!m_control.dischargeEnabled);
            });
    connect(ui::requireWidget<QPushButton>(view, "recoveryShortcut"), &QPushButton::clicked, this,
            &OverviewPage::settingsRequested);
    applyControlStatus(ControlStatus{}, false);
}

// snapshot 为外部展示快照（V、A、°C、%）；只更新界面，不推导电池业务状态。
void OverviewPage::applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities)
{
    Q_UNUSED(capabilities);
    const bool valid = readable(snapshot.quality);
    auto shown = [valid](double v)
    {
        return valid ? v : missing();
    };
    ui::value(m_voltage, shown(snapshot.voltage), "V");
    ui::value(m_current, shown(snapshot.current), "A");
    ui::value(m_temperature, shown(snapshot.temperature), "°C", 1);
    for (int i = 0; i < CellCount; ++i)
    {
        ui::value(m_cells[i], shown(snapshot.cells[i]), "V", 3);
    }
    m_minimum->setText("最低 " + number(shown(snapshot.minVoltage), 3) + " V");
    m_maximum->setText("最高 " + number(shown(snapshot.maxVoltage), 3) + " V");
    m_delta->setText("压差 " + number(shown(snapshot.deltaMillivolts), 0) + " mV");
    m_runState->setText(valid ? runStateText(snapshot.runState) : "等待数据");
    bool active = false, unknown = !valid;
    for (const auto state : snapshot.faultGroups)
    {
        active |= state == FaultState::Active;
        unknown |= state == FaultState::Unknown;
    }
    m_faultState->setText(!valid    ? "等待数据"
                          : active  ? "存在告警"
                          : unknown ? "状态未完整"
                                    : "无告警");
    ui::setRole(m_faultState, valid && active ? "danger" : "muted");
}
void OverviewPage::applyControlStatus(const ControlStatus &status, bool live)
{
    m_control = status;
    const bool known = live && status.available && status.mosKnown;
    m_chargeState->setText(known ? (status.chargeEnabled ? "已开启" : "已关闭") : "等待反馈");
    m_dischargeState->setText(known ? (status.dischargeEnabled ? "已开启" : "已关闭") : "等待反馈");
    ui::setRole(m_chargeState, known && status.chargeEnabled ? "accent" : "section");
    ui::setRole(m_dischargeState, known && status.dischargeEnabled ? "accent" : "section");
    m_chargeButton->setText(known && status.chargeEnabled ? "关闭充电" : "开启充电");
    m_dischargeButton->setText(known && status.dischargeEnabled ? "关闭放电" : "开启放电");
    m_chargeButton->setEnabled(known && status.configKnown && !status.pending);
    m_dischargeButton->setEnabled(known && status.configKnown && !status.pending);
    m_automatic->setText(live && status.available ? (status.automatic ? "已启用" : "已关闭")
                                                  : "等待配置");
    m_commandHint->setText(status.message.isEmpty() ? "开关状态以下位机回报为准" : status.message);
}
} // namespace bms
