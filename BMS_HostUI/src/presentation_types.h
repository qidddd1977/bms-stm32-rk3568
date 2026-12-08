#pragma once

#include <QMetaType>
#include <QPointF>
#include <QString>
#include <QVector>
#include <array>
#include <cmath>
#include <limits>

namespace bms
{
constexpr int CellCount = 5;
inline double missing()
{
    return std::numeric_limits<double>::quiet_NaN();
}

// 无效值使用 NaN，避免将“未收到数据”误显示成 0 V / 0% 或正常状态。
enum class DataQuality
{
    Waiting,
    Fresh,
    Stale,
    Disconnected,
    Preview
};
enum class RunState
{
    Unknown,
    Standby,
    Charging,
    Discharging,
    Fault,
    Recovery,
    Sleep,
    Enabled
};
enum class FaultState
{
    Unknown,
    Clear,
    Active
};

struct Capabilities
{
    bool soc = false;
    bool soh = false;
    bool balancing = false;
    bool balanceStop = false;
    bool faultReset = false;
    bool communication = false;
};

// 纯展示快照。后续由控制器填入；UI 不在这里进行 SOC/SOH、保护或均衡计算。
struct Snapshot
{
    quint16 sequence = 0;
    DataQuality quality = DataQuality::Waiting;
    double voltage = missing();
    double current = missing();
    double temperature = missing();
    std::array<double, CellCount> cells{{missing(), missing(), missing(), missing(), missing()}};
    double minVoltage = missing();
    double maxVoltage = missing();
    double deltaMillivolts = missing();
    QString socHint;
    QString sohHint;
    bool balanceKnown = false;
    bool balanceArmed = false;
    bool balancePending = false;
    quint8 balanceReason = 0;
    QString balanceMessage;
    double soc = missing();
    double soh = missing();
    RunState runState = RunState::Unknown;
    std::array<FaultState, 4> faultGroups{
        {FaultState::Unknown, FaultState::Unknown, FaultState::Unknown, FaultState::Unknown}};
    std::array<bool, CellCount> balancing{{false, false, false, false, false}};
    double overvoltage = missing();
    double undervoltage = missing();
};

// 时间由外部提供且必须单调递增，单位秒。NaN 样本会在图上形成断线。
struct TrendSample
{
    double seconds = 0.0;
    double voltage = missing();
    double current = missing();
    std::array<double, CellCount> cells{{missing(), missing(), missing(), missing(), missing()}};
};

// 电量和均衡扩展按同一遥测周期匹配，未知数值仍使用 NaN。
struct HealthStatus
{
    quint16 sequence = 0;
    quint8 flags = 0;
    quint8 profile = 0;
    double soc = missing();
    double soh = missing();
    double designMah = missing();
    double learnedMah = missing();
    double cycles = missing();
};
struct BalanceStatus
{
    quint16 sequence = 0;
    quint16 transaction = 0;
    quint8 actualMask = 0;
    quint8 allowedMask = 0;
    quint8 reason = 0;
    bool available = false;
    bool known = false;
    bool armed = false;
    bool storageError = false;
};

struct BalanceRequest
{
    double deltaMillivolts = 0.0;
    double minimumVoltage = 0.0;
    std::array<bool, CellCount> channels{{false, false, false, false, false}};
};

// 恢复阈值与保护跳闸阈值分开；单位 V、A、℃，下位机再次校验。
struct RecoveryConfig
{
    double overvoltage = 3.90;
    double undervoltage = 3.10;
    double chargeCurrent = 3.0;
    double dischargeCurrent = -3.0;
    double chargeMinimum = 0.0;
    double chargeMaximum = 45.0;
    double dischargeMinimum = 0.0;
    double dischargeMaximum = 50.0;
    bool automatic = true;
};

struct ControlStatus
{
    bool available = false;
    bool mosKnown = false;
    bool chargeEnabled = false;
    bool dischargeEnabled = false;
    bool automatic = false;
    bool configKnown = false;
    bool pending = false;
    quint16 revision = 0;
    RecoveryConfig config;
    QString message;
};

struct ConnectionRequest
{
    QString interfaceName;
    int bitrate = 0;
};

// 通信状态与电池数据质量分别展示；收到原始帧不等于收到有效电池数据。
struct CommunicationStatus
{
    bool available = false;
    bool connected = false;
    bool deviceResponding = false;
    QString interfaceName;
    int requestedBitrate = 0;
    quint64 receivedFrames = 0;
    QString lastFrame;
    QString message;
};
struct AlarmRecord
{
    QString time;
    QString category;
    QString description;
    QString state;
};

inline bool readable(DataQuality quality)
{
    return quality == DataQuality::Fresh || quality == DataQuality::Preview;
}

inline QString number(double value, int decimals = 2)
{
    return std::isfinite(value) ? QString::number(value, 'f', decimals) : QStringLiteral("—");
}

inline QString runStateText(RunState state)
{
    switch (state)
    {
    case RunState::Standby:
        return QStringLiteral("待机");
    case RunState::Charging:
        return QStringLiteral("充电使能");
    case RunState::Discharging:
        return QStringLiteral("放电使能");
    case RunState::Fault:
        return QStringLiteral("故障");
    case RunState::Recovery:
        return QStringLiteral("恢复中");
    case RunState::Enabled:
        return QStringLiteral("充放电使能");
    case RunState::Sleep:
        return QStringLiteral("休眠");
    default:
        return QStringLiteral("等待数据");
    }
}
} // namespace bms

Q_DECLARE_METATYPE(bms::Snapshot)
Q_DECLARE_METATYPE(bms::TrendSample)
Q_DECLARE_METATYPE(bms::BalanceRequest)
Q_DECLARE_METATYPE(bms::ConnectionRequest)
Q_DECLARE_METATYPE(bms::CommunicationStatus)
Q_DECLARE_METATYPE(bms::AlarmRecord)
Q_DECLARE_METATYPE(QVector<bms::AlarmRecord>)

Q_DECLARE_METATYPE(bms::RecoveryConfig)
Q_DECLARE_METATYPE(bms::ControlStatus)
