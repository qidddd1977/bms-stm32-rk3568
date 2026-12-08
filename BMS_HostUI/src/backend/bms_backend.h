#pragma once

#include "can_protocol.h"
#include "control_protocol.h"
#include "gauge_protocol.h"
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

namespace bms
{
// 后端协调器：连接管理、数据质量、展示快照及命令生命周期的入口。
// 由应用控制器放入工作线程；设备和定时器操作均在该线程事件循环中执行。
class BmsBackend : public QObject
{
    Q_OBJECT

  public:
    explicit BmsBackend(QObject *parent = nullptr);

  public slots:
    void initialize();
    void requestConnection(const bms::ConnectionRequest &request);
    void disconnectDevice();
    void requestBalanceStart(const bms::BalanceRequest &request);
    void requestBalanceStop();
    void requestFaultReset();
    void requestCharge(bool enabled);
    void requestDischarge(bool enabled);
    void requestRecoveryConfig(const bms::RecoveryConfig &config);

  signals:
    // 后续通过 Qt::QueuedConnection 对接 MainWindow 的对应展示槽。
    void snapshotUpdated(const bms::Snapshot &snapshot);
    void trendSampleReady(const bms::TrendSample &sample);
    void capabilitiesUpdated(const bms::Capabilities &capabilities);
    void communicationUpdated(const bms::CommunicationStatus &status);
    void healthSampleReady(double seconds, double soc, double soh);
    void controlUpdated(const bms::ControlStatus &status);
    void errorOccurred(const QString &message);
    void commandRejected(const QString &command, const QString &reason);

  private:
    void handleFrame(const CanFrame &frame);
    void handleConnectionChanged(bool connected);
    void handleTransportError(const QString &message);
    void publishUnavailable(DataQuality quality);
    void publishCommunication();
    void checkDataTimeout();
    void sendPing();
    void handleGaugeFrame(const CanFrame &frame);
    void publishBatterySnapshot();
    void publishCapabilities();
    void clearGauge();
    void confirmBalance(const BalanceStatus &status);
    Snapshot m_snapshot;
    GaugeProtocol m_gaugeProtocol;
    HealthStatus m_health;
    BalanceStatus m_balance;
    qint64 m_lastHealth = -1;
    qint64 m_lastBalance = -1;
    qint64 m_lastHealthHistory = -1;
    qint64 m_lastPingAt = -1;

    bool controlReady();
    void beginControl(const QVector<CanFrame> &frames, const QString &description);
    void sendControlPart();
    void handleControlReply(quint8 opcode, quint16 transaction, quint8 result);
    void handleControlStatus(const ControlStatus &status);
    void finishControl(const QString &message, bool success);
    void publishControl();
    void clearControl(const QString &message);

    ControlProtocol m_controlProtocol;
    ControlStatus m_control;
    QVector<CanFrame> m_commands;
    RecoveryConfig m_requestedConfig;
    int m_commandIndex = 0;
    bool m_waitReadback = false;
    quint16 m_expectedRevision = 0;
    qint64 m_commandSent = -1;
    qint64 m_lastControl = -1;
    CanTransport *m_transport;
    CanProtocol m_protocol;
    QTimer *m_statusTimer;
    QElapsedTimer m_clock;
    CommunicationStatus m_communication;
    bool m_statusDirty = false;
    bool m_protocolWarningReported = false;
    qint64 m_lastDataNanoseconds = -1;
    quint16 m_nextTransaction = 0;
    quint16 m_pendingPing = 0;
    qint64 m_pingSentNanoseconds = -1;
};
} // namespace bms
