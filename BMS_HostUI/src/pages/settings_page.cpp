#include "settings_page.h"
#include "widgets/view_helpers.h"
#include <QButtonGroup>
#include <QRegularExpressionValidator>

namespace bms
{
// view 是 Designer 创建的页面；控制器不创建或持有静态布局。
SettingsPage::SettingsPage(QWidget *view) : QObject(view)
{
    bindWidgets(view);
    connectSignals();
    applySnapshot(Snapshot{}, Capabilities{});
}

// 按 .ui 中的对象名绑定控件；若重命名，应同步更新这里的绑定。
void SettingsPage::bindWidgets(QWidget *view)
{
    m_interface = ui::requireWidget<QLineEdit>(view, "interfaceName");
    m_bitrate = ui::requireWidget<QComboBox>(view, "bitrate");
    m_status = ui::requireWidget<QLabel>(view, "connectionStatus");
    const std::array<const char *, 8> names{
        {"recoveryOvervoltage", "recoveryUndervoltage", "recoveryChargeCurrent",
         "recoveryDischargeCurrent", "recoveryChargeMinimum", "recoveryChargeMaximum",
         "recoveryDischargeMinimum", "recoveryDischargeMaximum"}};
    for (int index = 0; index < 8; ++index)
    {
        m_recoveryFields[index] = ui::requireWidget<QDoubleSpinBox>(view, names[index]);
    }
    m_automatic = ui::requireWidget<QCheckBox>(view, "automaticRecovery");
    m_recoveryStatus = ui::requireWidget<QLabel>(view, "recoveryConfigStatus");
    m_applyRecovery = ui::requireWidget<QPushButton>(view, "applyRecovery");
    m_reloadRecovery = ui::requireWidget<QPushButton>(view, "reloadRecovery");
    m_hint = ui::requireWidget<QLabel>(view, "connectionHint");
    m_connect = ui::requireWidget<QPushButton>(view, "connectDevice");
}

void SettingsPage::connectSignals()
{
    for (auto *field : m_recoveryFields)
    {
        connect(field, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                [this]
                {
                    if (!m_loading)
                    {
                        m_dirty = true;
                        updateRecoveryActions();
                    }
                });
    }
    connect(m_automatic, &QCheckBox::toggled, this,
            [this]
            {
                if (!m_loading)
                {
                    m_dirty = true;
                    updateRecoveryActions();
                }
            });
    connect(m_reloadRecovery, &QPushButton::clicked, this, &SettingsPage::loadRecoveryForm);
    connect(m_applyRecovery, &QPushButton::clicked, this,
            [this]
            {
                emit recoveryConfigRequested(recoveryForm());
            });

    // 仅校验配置表单，不执行网络配置或设备通信。
    m_interface->setValidator(
        new QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9_.:-]{1,15}"), m_interface));
    const std::array<int, 5> bitrates{{0, 125000, 250000, 500000, 1000000}};
    for (int index = 0; index < static_cast<int>(bitrates.size()); ++index)
    {
        m_bitrate->setItemData(index, bitrates[index]);
    }
    connect(m_interface, &QLineEdit::textChanged, this,
            [this]
            {
                updateConnectButton();
            });
    connect(m_bitrate, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this]
            {
                updateConnectButton();
            });
    connect(m_connect, &QPushButton::clicked, this,
            [this]
            {
                if (m_communication.connected)
                {
                    emit disconnectionRequested();
                    return;
                }
                emit connectionRequested(
                    {m_interface->text().trimmed(), m_bitrate->currentData().toInt()});
            });
}

// snapshot 为外部展示快照（V、A、°C、%）；只更新界面，不推导电池业务状态。
void SettingsPage::applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities)
{
    m_backendAvailable = capabilities.communication;
    m_live = snapshot.quality == DataQuality::Fresh;
    m_status->setText(snapshot.quality == DataQuality::Preview        ? "演示数据"
                      : snapshot.quality == DataQuality::Fresh        ? "数据已更新"
                      : snapshot.quality == DataQuality::Stale        ? "数据超时"
                      : snapshot.quality == DataQuality::Disconnected ? "连接已断开"
                                                                      : "等待数据");
    updateRecoveryActions();
    updateConnectButton();
}

void SettingsPage::applyCommunicationStatus(const CommunicationStatus &status)
{
    const bool synchronizeConfiguration =
        status.connected || status.interfaceName != m_communication.interfaceName ||
        status.requestedBitrate != m_communication.requestedBitrate;
    m_communication = status;
    if (synchronizeConfiguration && !status.interfaceName.isEmpty())
    {
        m_interface->setText(status.interfaceName);
        const int index = m_bitrate->findData(status.requestedBitrate);
        if (index >= 0)
        {
            m_bitrate->setCurrentIndex(index);
        }
    }
    if (status.available)
    {
        m_status->setText(status.connected
                              ? QStringLiteral("CAN 已连接 · RX %1").arg(status.receivedFrames)
                              : QStringLiteral("CAN 未连接"));
    }
    updateConnectButton();
}

void SettingsPage::updateConnectButton()
{
    const bool complete = m_interface->hasAcceptableInput() && m_bitrate->currentData().toInt() > 0;
    m_connect->setEnabled(m_backendAvailable && (complete || m_communication.connected));
    m_connect->setText(m_communication.connected ? QStringLiteral("断开连接")
                                                 : QStringLiteral("连接设备"));
    m_interface->setEnabled(!m_communication.connected);
    m_bitrate->setEnabled(!m_communication.connected);
    m_hint->setText(m_communication.available
                        ? m_communication.message +
                              (m_communication.lastFrame.isEmpty()
                                   ? QString()
                                   : QStringLiteral("\n") + m_communication.lastFrame)
                    : !m_backendAvailable ? "通信功能尚未接入"
                    : !complete           ? "请填写接口名并选择通信速率"
                                          : "接口速率需预先在 Linux 配置，点击后连接");
}
void SettingsPage::applyControlStatus(const ControlStatus &status)
{
    const bool reload =
        status.configKnown && (!m_formKnown || status.revision != m_control.revision);
    m_control = status;
    if (reload)
    {
        loadRecoveryForm();
    }
    if (!status.configKnown)
    {
        m_formKnown = false;
        m_loading = true;
        for (auto *field : m_recoveryFields)
        {
            field->clear();
        }
        m_automatic->setChecked(false);
        m_loading = false;
    }
    updateRecoveryActions();
}

void SettingsPage::loadRecoveryForm()
{
    if (!m_control.configKnown)
    {
        return;
    }
    const RecoveryConfig &config = m_control.config;
    const std::array<double, 8> values{{config.overvoltage, config.undervoltage,
                                        config.chargeCurrent, config.dischargeCurrent,
                                        config.chargeMinimum, config.chargeMaximum,
                                        config.dischargeMinimum, config.dischargeMaximum}};
    m_loading = true;
    for (int index = 0; index < 8; ++index)
    {
        m_recoveryFields[index]->setValue(values[index]);
    }
    m_automatic->setChecked(config.automatic);
    m_loading = false;
    m_formKnown = true;
    m_dirty = false;
    updateRecoveryActions();
}

RecoveryConfig SettingsPage::recoveryForm() const
{
    RecoveryConfig config;
    config.overvoltage = m_recoveryFields[0]->value();
    config.undervoltage = m_recoveryFields[1]->value();
    config.chargeCurrent = m_recoveryFields[2]->value();
    config.dischargeCurrent = m_recoveryFields[3]->value();
    config.chargeMinimum = m_recoveryFields[4]->value();
    config.chargeMaximum = m_recoveryFields[5]->value();
    config.dischargeMinimum = m_recoveryFields[6]->value();
    config.dischargeMaximum = m_recoveryFields[7]->value();
    config.automatic = m_automatic->isChecked();
    return config;
}

void SettingsPage::updateRecoveryActions()
{
    const bool enabled =
        m_live && m_control.available && m_control.mosKnown && m_formKnown && !m_control.pending;
    for (auto *field : m_recoveryFields)
    {
        field->setEnabled(enabled);
    }
    m_automatic->setEnabled(enabled);
    m_reloadRecovery->setEnabled(enabled);
    m_applyRecovery->setEnabled(enabled && m_dirty);
    m_recoveryStatus->setText(!m_formKnown                    ? "等待下位机配置"
                              : m_dirty && !m_control.pending ? "参数已修改，点击应用后等待设备确认"
                              : !m_control.message.isEmpty()  ? m_control.message
                                                              : "已读取设备配置");
}
} // namespace bms
