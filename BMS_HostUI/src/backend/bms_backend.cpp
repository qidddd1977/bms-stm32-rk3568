#include "bms_backend.h"
#include <QByteArray>

namespace bms
{
BmsBackend::BmsBackend(QObject *parent)
    : QObject(parent), m_transport(new CanTransport(this)), m_statusTimer(new QTimer(this))
{
    // 父子对象随协调器统一释放或迁移线程；构造时不打开任何设备。
    connect(m_transport, &CanTransport::frameReceived, this, &BmsBackend::handleFrame);
    connect(m_transport, &CanTransport::connectionChanged, this,
            &BmsBackend::handleConnectionChanged);
    connect(m_transport, &CanTransport::errorOccurred, this, &BmsBackend::handleTransportError);
    // 原始帧计数最多每 200 ms 刷新一次界面，避免高频 CAN 信号淹没 GUI 队列。
    m_statusTimer->setInterval(200);
    connect(m_statusTimer, &QTimer::timeout, this, &BmsBackend::checkDataTimeout);
}

void BmsBackend::initialize()
{
    m_clock.start();
    m_communication.available = true;
    m_communication.message = QStringLiteral("请选择已配置的 CAN 接口进行连接");
    m_statusTimer->start();
    publishUnavailable(DataQuality::Waiting);
    publishCommunication();
}

void BmsBackend::requestConnection(const ConnectionRequest &request)
{
    // 重连先清除旧组帧数据；在收到完整有效数据前只能展示等待状态。
    m_transport->closeConnection();
    m_protocol.reset();
    m_communication.interfaceName = request.interfaceName.trimmed();
    m_communication.requestedBitrate = request.bitrate;
    m_communication.receivedFrames = 0;
    m_communication.lastFrame.clear();
    m_protocolWarningReported = false;
    publishUnavailable(DataQuality::Waiting);
    m_transport->openConnection(request);
}

void BmsBackend::disconnectDevice()
{
    m_transport->closeConnection();
}

void BmsBackend::handleConnectionChanged(bool connected)
{
    m_protocol.reset();
    m_lastDataNanoseconds = -1;
    m_communication.connected = connected;
    m_communication.deviceResponding = false;
    m_pingSentNanoseconds = -1;
    m_communication.message = connected
                                  ? QStringLiteral("CAN 已连接，等待报文；实际速率由 Linux 预设")
                                  : QStringLiteral("CAN 已断开，可重新选择接口连接");
    publishUnavailable(connected ? DataQuality::Waiting : DataQuality::Disconnected);
    publishCommunication();
    if (connected)
    {
        sendPing();
    }
}

void BmsBackend::handleTransportError(const QString &message)
{
    if (!m_transport->isOpen())
    {
        publishUnavailable(DataQuality::Disconnected);
    }
    m_communication.message = message;
    publishCommunication();
    emit errorOccurred(message);
}

void BmsBackend::publishUnavailable(DataQuality quality)
{
    clearGauge();
    m_snapshot = Snapshot{};
    m_snapshot.quality = quality;
    clearControl(QStringLiteral("控制状态未就绪"));
    emit snapshotUpdated(m_snapshot);
    emit healthSampleReady(m_clock.nsecsElapsed() / 1.0e9, missing(), missing());
    publishCapabilities();
}

void BmsBackend::publishCommunication()
{
    m_statusDirty = false;
    emit communicationUpdated(m_communication);
}

void BmsBackend::checkDataTimeout()
{
    const qint64 now = m_clock.nsecsElapsed();
    if (m_lastHealth >= 0 && now - m_lastHealth > 2000000000LL)
    {
        m_lastHealth = -1;
        m_health = HealthStatus{};
        m_gaugeProtocol.reset();
        emit healthSampleReady(now / 1.0e9, missing(), missing());
        publishBatterySnapshot();
        publishCapabilities();
    }
    if (m_lastBalance >= 0 && now - m_lastBalance > 2000000000LL)
    {
        m_lastBalance = -1;
        m_balance = BalanceStatus{};
        publishBatterySnapshot();
        publishCapabilities();
    }
    // 均衡运行时每秒 Ping 续租；GUI/应用退出或链路丢失后，下位机 5 秒内停均衡。
    if (m_balance.armed && m_transport->isOpen() && m_pingSentNanoseconds < 0 &&
        (m_lastPingAt < 0 || now - m_lastPingAt >= 1000000000LL))
    {
        sendPing();
    }
    if (!m_commands.isEmpty() && m_commandSent >= 0 && now - m_commandSent > 2000000000LL)
    {
        // 写命令不自动重试，超时可能已执行，须以之后的设备回报为准。
        finishControl(QStringLiteral("请求超时，执行结果未确认，请查看设备反馈"), false);
    }
    if (m_lastControl >= 0 && now - m_lastControl > 2000000000LL)
    {
        clearControl(QStringLiteral("控制状态超时"));
    }
    if (m_pingSentNanoseconds >= 0 && m_clock.nsecsElapsed() - m_pingSentNanoseconds > 2000000000LL)
    {
        m_pingSentNanoseconds = -1;
        m_communication.message = QStringLiteral("CAN 已连接，但 STM32 Ping 请求超时");
        m_statusDirty = true;
        emit errorOccurred(m_communication.message);
    }
    // 只有曾收到完整电池数据时才判定电池数据超时，原始帧不能刷新该计时。
    if (m_lastDataNanoseconds >= 0 && m_clock.nsecsElapsed() - m_lastDataNanoseconds > 3000000000LL)
    {
        m_lastDataNanoseconds = -1;
        m_communication.deviceResponding = false;
        publishUnavailable(DataQuality::Stale);
        TrendSample gap;
        gap.seconds = m_clock.nsecsElapsed() / 1.0e9;
        emit trendSampleReady(gap);
        m_communication.message = QStringLiteral("电池数据超时，实时读数已清空");
        m_statusDirty = true;
    }
    if (m_statusDirty)
    {
        publishCommunication();
    }
}

void BmsBackend::sendPing()
{
    CanFrame request;
    QString error;
    m_pendingPing = ++m_nextTransaction;
    if (!m_protocol.encodeReadRequest(1, m_pendingPing, request, error))
    {
        emit errorOccurred(error);
        return;
    }
    if (m_transport->sendFrame(request))
    {
        m_pingSentNanoseconds = m_clock.nsecsElapsed();
        m_lastPingAt = m_pingSentNanoseconds;
    }
}

void BmsBackend::handleFrame(const CanFrame &frame)
{
    ++m_communication.receivedFrames;
    const QByteArray payload(reinterpret_cast<const char *>(frame.data.data()), frame.length);
    m_communication.lastFrame =
        QStringLiteral("ID 0x%1 [%2] %3")
            .arg(frame.identifier, frame.extended ? 8 : 3, 16, QLatin1Char('0'))
            .arg(frame.length)
            .arg(QString::fromLatin1(payload.toHex(' ')).toUpper());
    m_statusDirty = true;
    if (!frame.extended && frame.identifier == 0x301U)
    {
        quint8 opcode = 0;
        quint16 transaction = 0;
        quint8 result = 0;
        QString replyError;
        if (!m_protocol.decodeReply(frame, opcode, transaction, result, replyError))
        {
            emit errorOccurred(replyError);
        }
        else if (opcode == 1 && transaction == m_pendingPing && m_pingSentNanoseconds >= 0)
        {
            m_pingSentNanoseconds = -1;
            m_communication.deviceResponding = result == 0;
            m_communication.message = result == 0 ? QStringLiteral("STM32 Ping 应答正常")
                                                  : QStringLiteral("STM32 拒绝了 Ping 请求");
        }
        handleControlReply(opcode, transaction, result);
        return;
    }
    if (!frame.extended &&
        (frame.identifier == 0x204 || (frame.identifier >= 0x210 && frame.identifier <= 0x213)))
    {
        ControlStatus status;
        if (m_controlProtocol.decode(frame, status))
        {
            if (frame.identifier == 0x204)
            {
                m_lastControl = m_clock.nsecsElapsed();
            }
            handleControlStatus(status);
        }
        return;
    }
    if (!frame.extended && frame.identifier >= 0x220 && frame.identifier <= 0x222)
    {
        handleGaugeFrame(frame);
        return;
    }
    Snapshot snapshot;
    QString error;
    const DecodeStatus status = m_protocol.decodeSnapshot(frame, snapshot, error);
    switch (status)
    {
    case DecodeStatus::SnapshotReady:
    {
        const bool recovering = m_lastDataNanoseconds < 0;
        // 协议层仅可在完整周期校验通过后返回此状态；未知字段不能补成零。
        snapshot.quality = DataQuality::Fresh;
        m_lastDataNanoseconds = m_clock.nsecsElapsed();
        m_snapshot = snapshot;
        publishBatterySnapshot();
        TrendSample sample;
        sample.seconds = m_lastDataNanoseconds / 1.0e9;
        sample.voltage = snapshot.voltage;
        sample.current = snapshot.current;
        sample.cells = snapshot.cells;
        emit trendSampleReady(sample);
        if (recovering && !m_communication.deviceResponding && m_pingSentNanoseconds < 0)
        {
            sendPing();
        }
        m_communication.message = m_communication.deviceResponding
                                      ? QStringLiteral("电池数据已更新 · 双向通信正常")
                                      : QStringLiteral("已收到有效电池数据");
        break;
    }
    case DecodeStatus::InvalidFrame:
        emit errorOccurred(error);
        break;
    case DecodeStatus::NotConfigured:
        m_communication.message = QStringLiteral("已收到 CAN 帧，电池协议尚未定义");
        if (!m_protocolWarningReported)
        {
            m_protocolWarningReported = true;
            emit errorOccurred(error);
        }
        break;
    case DecodeStatus::Incomplete:
        if (m_lastDataNanoseconds < 0)
        {
            m_communication.message = QStringLiteral("已收到 CAN 帧，等待完整电池数据");
        }
        break;
    case DecodeStatus::Ignored:
        if (m_lastDataNanoseconds < 0)
        {
            m_communication.message = QStringLiteral("已收到 CAN 帧，等待完整电池数据");
        }
        break;
    }
}

void BmsBackend::requestBalanceStart(const BalanceRequest &request)
{
    if (!controlReady())
    {
        return;
    }
    QString error;
    if (!GaugeProtocol::validateBalance(request, error))
    {
        finishControl(error, false);
        return;
    }
    if (m_lastBalance < 0 || !m_balance.available || !m_balance.known || m_balance.armed)
    {
        finishControl(QStringLiteral("均衡状态未就绪或已运行，请先停止"), false);
        return;
    }
    quint8 mask = 0;
    for (int index = 0; index < CellCount; ++index)
    {
        if (request.channels[index])
        {
            mask |= quint8(1U << index);
        }
    }
    const quint16 transaction = ++m_nextTransaction;
    beginControl({ControlProtocol::command(0x30, transaction, qRound(request.deltaMillivolts),
                                           qRound(request.minimumVoltage * 1000)),
                  ControlProtocol::command(0x31, transaction, mask)},
                 QStringLiteral("启动均衡"));
}

void BmsBackend::requestBalanceStop()
{
    if (!m_transport->isOpen())
    {
        emit commandRejected(QStringLiteral("停止均衡"), QStringLiteral("CAN 未连接"));
        return;
    }
    // 停止优先于待确认命令，不要求电池采样有效；实际停止仍须应答与寄存器回读。
    beginControl({ControlProtocol::command(0x32, ++m_nextTransaction)}, QStringLiteral("停止均衡"));
}

void BmsBackend::requestFaultReset()
{
    if (!controlReady())
    {
        return;
    }
    beginControl({ControlProtocol::command(0x12, ++m_nextTransaction)}, QStringLiteral("手动恢复"));
}

void BmsBackend::requestCharge(bool enabled)
{
    if (!controlReady())
    {
        return;
    }
    beginControl({ControlProtocol::command(0x10, ++m_nextTransaction, enabled ? 1 : 0)},
                 enabled ? QStringLiteral("开启充电") : QStringLiteral("关闭充电"));
}

void BmsBackend::requestDischarge(bool enabled)
{
    if (!controlReady())
    {
        return;
    }
    beginControl({ControlProtocol::command(0x11, ++m_nextTransaction, enabled ? 1 : 0)},
                 enabled ? QStringLiteral("开启放电") : QStringLiteral("关闭放电"));
}

void BmsBackend::requestRecoveryConfig(const RecoveryConfig &config)
{
    if (!controlReady())
    {
        return;
    }
    QString error;
    if (!ControlProtocol::validate(config, error))
    {
        finishControl(error, false);
        return;
    }
    m_requestedConfig = config;
    beginControl(ControlProtocol::configuration(config, ++m_nextTransaction),
                 QStringLiteral("应用恢复配置"));
}

bool BmsBackend::controlReady()
{
    if (!m_transport->isOpen() || m_lastDataNanoseconds < 0 || !m_control.available ||
        !m_control.mosKnown || !m_control.configKnown || !m_commands.isEmpty())
    {
        m_control.message = QStringLiteral("设备状态未就绪或有请求正在处理");
        publishControl();
        return false;
    }
    return true;
}

void BmsBackend::beginControl(const QVector<CanFrame> &frames, const QString &description)
{
    m_commands = frames;
    m_expectedRevision = quint16(m_control.revision + 1U);
    m_commandIndex = 0;
    m_waitReadback = false;
    m_control.pending = true;
    m_control.message = description + QStringLiteral("：等待下位机确认");
    publishControl();
    sendControlPart();
}

void BmsBackend::sendControlPart()
{
    m_commandSent = m_clock.nsecsElapsed();
    if (!m_transport->sendFrame(m_commands.at(m_commandIndex)))
    {
        finishControl(QStringLiteral("CAN 发送失败，结果未确认"), false);
    }
}

void BmsBackend::handleControlReply(quint8 opcode, quint16 transaction, quint8 result)
{
    if (m_commands.isEmpty() || m_waitReadback)
    {
        return;
    }
    const CanFrame &pending = m_commands.at(m_commandIndex);
    const quint16 expected = quint16(pending.data[2]) | (quint16(pending.data[3]) << 8);
    if (opcode != pending.data[1] || transaction != expected)
    {
        return;
    }
    if (result != 0)
    {
        const QStringList reasons{QStringLiteral("成功"),
                                  QStringLiteral("报文格式错误"),
                                  QStringLiteral("命令不支持"),
                                  QStringLiteral("参数或配置顺序无效"),
                                  QStringLiteral("保护条件未满足，拒绝开启或恢复"),
                                  QStringLiteral("AFE 操作或回读失败"),
                                  QStringLiteral("设备忙，请稍后重试")};
        finishControl(result < reasons.size() ? reasons[result] : QStringLiteral("设备拒绝请求"),
                      false);
        return;
    }
    if (++m_commandIndex < m_commands.size())
    {
        sendControlPart();
        return;
    }
    m_waitReadback = true;
    m_commandSent = m_clock.nsecsElapsed();
}

void BmsBackend::handleControlStatus(const ControlStatus &status)
{
    const bool pending = m_control.pending;
    const bool becameReady =
        status.available && status.configKnown && (!m_control.available || !m_control.configKnown);
    const QString message =
        !pending && becameReady ? QStringLiteral("状态回读正常") : m_control.message;
    m_control = status;
    m_control.pending = pending;
    m_control.message = message;
    if (m_waitReadback && !m_commands.isEmpty())
    {
        const CanFrame &command = m_commands.first();
        const quint8 opcode = command.data[1];
        bool confirmed = false;
        if (opcode == 0x10)
        {
            confirmed = status.mosKnown && status.chargeEnabled == bool(command.data[4]);
        }
        else if (opcode == 0x11)
        {
            confirmed = status.mosKnown && status.dischargeEnabled == bool(command.data[4]);
        }
        else if (opcode == 0x12)
        {
            confirmed = status.mosKnown;
        }
        else if (opcode == 0x20 && status.configKnown && status.revision == m_expectedRevision)
        {
            const auto expected = ControlProtocol::configuration(m_requestedConfig, 0);
            const auto actual = ControlProtocol::configuration(status.config, 0);
            confirmed = true;
            for (int index = 0; index < actual.size(); ++index)
            {
                confirmed = confirmed && expected[index].data == actual[index].data;
            }
        }
        if (confirmed)
        {
            finishControl(QStringLiteral("下位机已执行，反馈已确认"), true);
            return;
        }
    }
    publishControl();
}

void BmsBackend::finishControl(const QString &message, bool success)
{
    m_commands.clear();
    m_control.pending = false;
    m_control.message = message;
    m_waitReadback = false;
    m_commandSent = -1;
    publishControl();
    if (!success)
    {
        emit commandRejected(QStringLiteral("设备控制"), message);
    }
}

void BmsBackend::publishControl()
{
    emit controlUpdated(m_control);
    publishCapabilities();
    if (m_snapshot.quality == DataQuality::Fresh)
    {
        publishBatterySnapshot();
    }
}

void BmsBackend::clearControl(const QString &message)
{
    m_commands.clear();
    m_controlProtocol.reset();
    m_control = ControlStatus{};
    m_control.message = message;
    m_waitReadback = false;
    m_commandSent = -1;
    m_lastControl = -1;
    publishControl();
}
void BmsBackend::clearGauge()
{
    m_gaugeProtocol.reset();
    m_health = HealthStatus{};
    m_balance = BalanceStatus{};
    m_lastHealth = m_lastBalance = m_lastHealthHistory = -1;
}

void BmsBackend::handleGaugeFrame(const CanFrame &frame)
{
    if (frame.identifier == 0x222)
    {
        BalanceStatus status;
        if (!GaugeProtocol::decodeBalance(frame, status) || m_lastDataNanoseconds < 0 ||
            status.sequence != m_snapshot.sequence)
        {
            return;
        }
        m_balance = status;
        m_lastBalance = m_clock.nsecsElapsed();
        confirmBalance(status);
        publishCapabilities();
        publishBatterySnapshot();
        return;
    }
    HealthStatus health;
    if (!m_gaugeProtocol.decodeHealth(frame, health) || m_lastDataNanoseconds < 0 ||
        health.sequence != m_snapshot.sequence)
    {
        return;
    }
    m_health = health;
    m_lastHealth = m_clock.nsecsElapsed();
    publishCapabilities();
    publishBatterySnapshot();
    if (m_lastHealthHistory < 0 || m_lastHealth - m_lastHealthHistory >= 1000000000LL)
    {
        m_lastHealthHistory = m_lastHealth;
        emit healthSampleReady(m_lastHealth / 1.0e9, health.soc, health.soh);
    }
}

void BmsBackend::confirmBalance(const BalanceStatus &status)
{
    if (!m_waitReadback || m_commands.isEmpty())
    {
        return;
    }
    const CanFrame &last = m_commands.last();
    const quint16 transaction = quint16(last.data[2]) | (quint16(last.data[3]) << 8);
    if (status.transaction != transaction || !status.known)
    {
        return;
    }
    if ((last.data[1] == 0x31 && status.armed && status.allowedMask == last.data[4]) ||
        (last.data[1] == 0x32 && !status.armed && status.actualMask == 0))
    {
        finishControl(QStringLiteral("下位机已执行，均衡回读已确认"), true);
    }
}

void BmsBackend::publishCapabilities()
{
    Capabilities capabilities;
    const bool fresh = m_snapshot.quality == DataQuality::Fresh && m_lastDataNanoseconds >= 0 &&
                       m_transport->isOpen();
    capabilities.communication = m_communication.available;
    capabilities.soc = capabilities.soh = fresh && m_lastHealth >= 0;
    const bool controls = fresh && m_control.available && m_control.mosKnown &&
                          m_control.configKnown && !m_control.pending;
    capabilities.faultReset = controls;
    capabilities.balancing = controls && m_lastBalance >= 0 && m_balance.available &&
                             m_balance.known && !m_balance.armed;
    capabilities.balanceStop = m_transport->isOpen() && m_lastBalance >= 0 && m_balance.available;
    emit capabilitiesUpdated(capabilities);
}

void BmsBackend::publishBatterySnapshot()
{
    Snapshot snapshot = m_snapshot;
    if (m_lastHealth >= 0 && snapshot.quality == DataQuality::Fresh)
    {
        snapshot.soc = m_health.soc;
        snapshot.soh = m_health.soh;
        snapshot.socHint = !(m_health.flags & 4U)   ? QStringLiteral("等待电芯参数配置")
                           : !(m_health.flags & 1U) ? QStringLiteral("等待静置 30 秒初始化")
                           : (m_health.flags & 32U) ? QStringLiteral("近似估算 · 均衡耗电未补偿")
                                                    : QStringLiteral("安时积分 · 通用曲线估算");
        snapshot.sohHint =
            std::isfinite(m_health.soh)
                ? QStringLiteral("容量学习 %1mAh · %2 等效循环")
                      .arg(number(m_health.learnedMah, 0), number(m_health.cycles, 2))
                : QStringLiteral("待完成放电容量学习，未标定");
        if (m_balance.storageError)
        {
            snapshot.sohHint += QStringLiteral(" · 保存失败");
        }
    }
    else
    {
        snapshot.soc = snapshot.soh = missing();
        snapshot.socHint = snapshot.sohHint = QStringLiteral("等待设备电量数据");
    }
    snapshot.balanceKnown = m_lastBalance >= 0 && m_balance.known;
    snapshot.balanceArmed = m_balance.armed;
    snapshot.balanceReason = m_balance.reason;
    snapshot.balancePending = m_control.pending;
    const bool balanceCommand = !m_commands.isEmpty() && m_commands.first().data[1] >= 0x30 &&
                                m_commands.first().data[1] <= 0x32;
    snapshot.balanceMessage = balanceCommand || m_control.message.contains(QStringLiteral("均衡"))
                                  ? m_control.message
                                  : QString();
    for (int index = 0; index < CellCount; ++index)
    {
        snapshot.balancing[index] = snapshot.balanceKnown && (m_balance.actualMask & (1U << index));
    }
    emit snapshotUpdated(snapshot);
}
} // namespace bms
