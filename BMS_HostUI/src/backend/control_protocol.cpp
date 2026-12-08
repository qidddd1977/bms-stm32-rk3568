#include "control_protocol.h"

namespace bms
{
namespace
{
quint16 unsigned16(const CanFrame &frame, int offset)
{
    return quint16(frame.data[offset]) | (quint16(frame.data[offset + 1]) << 8);
}
double signed16(const CanFrame &frame, int offset, double scale)
{
    const quint16 raw = unsigned16(frame, offset);
    return (raw >= 0x8000U ? int(raw) - 65536 : int(raw)) / scale;
}
void put16(CanFrame &frame, int offset, quint16 value)
{
    frame.data[offset] = quint8(value);
    frame.data[offset + 1] = quint8(value >> 8);
}
} // namespace

bool ControlProtocol::validate(const RecoveryConfig &config, QString &error)
{
    const std::array<double, 8> values{{config.overvoltage, config.undervoltage,
                                        config.chargeCurrent, config.dischargeCurrent,
                                        config.chargeMinimum, config.chargeMaximum,
                                        config.dischargeMinimum, config.dischargeMaximum}};
    for (double value : values)
    {
        if (!std::isfinite(value))
        {
            error = QStringLiteral("恢复阈值必须是有效数字");
            return false;
        }
    }
    if (config.overvoltage < 3.1 || config.overvoltage >= 4.0 || config.undervoltage <= 3.0 ||
        config.undervoltage >= config.overvoltage || config.chargeCurrent <= 0 ||
        config.chargeCurrent > 3.0 || config.dischargeCurrent < -3.0 ||
        config.dischargeCurrent >= 0 || config.chargeMinimum < 0 || config.chargeMaximum > 45 ||
        config.chargeMinimum >= config.chargeMaximum || config.dischargeMinimum < 0 ||
        config.dischargeMaximum > 50 || config.dischargeMinimum >= config.dischargeMaximum)
    {
        error = QStringLiteral("恢复窗口须处于原保护范围内，且下限小于上限");
        return false;
    }
    error.clear();
    return true;
}

CanFrame ControlProtocol::command(quint8 opcode, quint16 transaction, qint16 first, qint16 second)
{
    CanFrame frame;
    frame.identifier = 0x300;
    frame.length = 8;
    frame.data[0] = 1;
    frame.data[1] = opcode;
    put16(frame, 2, transaction);
    put16(frame, 4, quint16(first));
    put16(frame, 6, quint16(second));
    return frame;
}

QVector<CanFrame> ControlProtocol::configuration(const RecoveryConfig &config, quint16 transaction)
{
    // 全部参数同一事务，逐帧收到应答后发送下一帧，最终提交才生效。
    return {command(0x20, transaction, qRound(config.overvoltage * 1000),
                    qRound(config.undervoltage * 1000)),
            command(0x21, transaction, qRound(config.chargeCurrent * 1000),
                    qRound(config.dischargeCurrent * 1000)),
            command(0x22, transaction, qRound(config.chargeMinimum * 10),
                    qRound(config.chargeMaximum * 10)),
            command(0x23, transaction, qRound(config.dischargeMinimum * 10),
                    qRound(config.dischargeMaximum * 10)),
            command(0x24, transaction, config.automatic ? 1 : 0)};
}

void ControlProtocol::reset()
{
    m_status = ControlStatus{};
    m_nextPart = 0;
}

bool ControlProtocol::decode(const CanFrame &frame, ControlStatus &status)
{
    if (!frame.isValid() || frame.extended || frame.length != 8)
    {
        return false;
    }
    if (frame.identifier == 0x204)
    {
        if (frame.data[0] != 1 || (frame.data[1] & 0xC0U) != 0U || frame.data[5] > 3 ||
            frame.data[6] || frame.data[7])
        {
            return false;
        }
        // 无效回读不能污染已缓存状态或配置修订号。
        if ((frame.data[1] & 4U) != 0U && (frame.data[4] & 3U) != (frame.data[1] & 3U))
        {
            return false;
        }
        const quint16 revision = unsigned16(frame, 2);
        if (m_status.revision != revision)
        {
            m_status.configKnown = false;
            m_nextPart = 0;
        }
        m_status.revision = revision;
        m_status.available = (frame.data[1] & 0x30U) == 0x30U;
        m_status.mosKnown = (frame.data[1] & 4U) != 0U;
        m_status.chargeEnabled = (frame.data[1] & 1U) != 0U;
        m_status.dischargeEnabled = (frame.data[1] & 2U) != 0U;
        m_status.automatic = (frame.data[1] & 8U) != 0U;
        if (m_status.configKnown && m_status.config.automatic != m_status.automatic)
        {
            m_status.configKnown = false;
        }
        status = m_status;
        return true;
    }
    if (frame.identifier < 0x210 || frame.identifier > 0x213)
    {
        return false;
    }
    const int part = int(frame.identifier - 0x210);
    if (part == 0)
    {
        m_nextPart = 0;
    }
    if (!m_status.available || part != m_nextPart || frame.data[6] != 1 || frame.data[7] > 1 ||
        unsigned16(frame, 0) != m_status.revision || bool(frame.data[7]) != m_status.automatic)
    {
        m_nextPart = 0;
        return false;
    }
    m_parts[part] = frame;
    if (++m_nextPart < 4)
    {
        return false;
    }
    m_nextPart = 0;
    RecoveryConfig config;
    config.overvoltage = unsigned16(m_parts[0], 2) / 1000.0;
    config.undervoltage = unsigned16(m_parts[0], 4) / 1000.0;
    config.chargeCurrent = signed16(m_parts[1], 2, 1000);
    config.dischargeCurrent = signed16(m_parts[1], 4, 1000);
    config.chargeMinimum = signed16(m_parts[2], 2, 10);
    config.chargeMaximum = signed16(m_parts[2], 4, 10);
    config.dischargeMinimum = signed16(m_parts[3], 2, 10);
    config.dischargeMaximum = signed16(m_parts[3], 4, 10);
    config.automatic = m_status.automatic;
    QString error;
    if (!validate(config, error))
    {
        return false;
    }
    m_status.configKnown = true;
    m_status.config = config;
    status = m_status;
    return true;
}
} // namespace bms
