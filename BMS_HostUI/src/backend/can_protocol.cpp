#include "can_protocol.h"
#include <algorithm>

namespace bms
{
namespace
{
quint16 readU16(const CanFrame &frame, int offset)
{
    return quint16(frame.data[offset]) | (quint16(frame.data[offset + 1]) << 8);
}

quint32 readU32(const CanFrame &frame, int offset)
{
    return quint32(readU16(frame, offset)) | (quint32(readU16(frame, offset + 2)) << 16);
}

double voltage(const CanFrame &frame, int offset, bool valid)
{
    const quint16 raw = readU16(frame, offset);
    return valid && raw != 0xFFFFU ? raw / 1000.0 : missing();
}

FaultState faultState(quint16 faults, quint16 mask, bool valid)
{
    if (!valid)
    {
        return FaultState::Unknown;
    }
    return (faults & mask) != 0U ? FaultState::Active : FaultState::Clear;
}
} // namespace

bool CanProtocol::isConfigured() const
{
    return true; // 与 BMS_V2 的经典 CAN v1 协议对应，详见 CAN_PROTOCOL.md。
}

void CanProtocol::reset()
{
    m_nextPart = 0;
    m_hasCompleted = false;
}

DecodeStatus CanProtocol::decodeSnapshot(const CanFrame &frame, Snapshot &snapshot, QString &error)
{
    error.clear();
    if (!frame.isValid())
    {
        error = QStringLiteral("CAN 帧标识符或数据长度无效");
        return DecodeStatus::InvalidFrame;
    }
    if (frame.extended || frame.identifier < 0x200U || frame.identifier > 0x203U)
    {
        return DecodeStatus::Ignored;
    }
    if (frame.length != 8)
    {
        m_nextPart = 0;
        error = QStringLiteral("电池遥测帧必须为 8 字节");
        return DecodeStatus::InvalidFrame;
    }
    const int part = int(frame.identifier - 0x200U);
    const quint16 sequence = readU16(frame, 0);
    if (part == 0)
    {
        m_sequence = sequence;
        m_nextPart = 1;
        m_parts[0] = frame;
        return DecodeStatus::Incomplete;
    }
    if (m_nextPart != part || sequence != m_sequence)
    {
        m_nextPart = 0;
        return DecodeStatus::Incomplete;
    }
    m_parts[part] = frame;
    ++m_nextPart;
    if (part != 3)
    {
        return DecodeStatus::Incomplete;
    }
    m_nextPart = 0;
    if (m_hasCompleted && sequence == m_lastCompleteSequence)
    {
        return DecodeStatus::Ignored;
    }

    // 四帧同序号且顺序完整后一次性发布，不将缺帧、旧周期或重放拼成新数据。
    const auto &metadata = m_parts[3];
    const quint8 flags = metadata.data[3];
    if (metadata.data[2] != 1 || (flags & 0xE0U) != 0U || metadata.data[7] != 0 ||
        (metadata.data[6] > 5 && metadata.data[6] != 0xFF))
    {
        error = QStringLiteral("电池协议版本或状态字段无效");
        return DecodeStatus::InvalidFrame;
    }
    Snapshot decoded;
    for (int index = 0; index < 3; ++index)
    {
        decoded.cells[index] = voltage(m_parts[0], 2 + index * 2, (flags & 1U) != 0U);
    }
    decoded.cells[3] = voltage(m_parts[1], 2, (flags & 1U) != 0U);
    decoded.cells[4] = voltage(m_parts[1], 4, (flags & 1U) != 0U);
    decoded.voltage = voltage(m_parts[1], 6, (flags & 2U) != 0U);
    const quint32 rawCurrent = readU32(m_parts[2], 2);
    if ((flags & 4U) != 0U && rawCurrent != 0x80000000U)
    {
        const qint64 milliamps = (rawCurrent & 0x80000000U) != 0U
                                     ? qint64(rawCurrent) - 0x100000000LL
                                     : qint64(rawCurrent);
        decoded.current = milliamps / 1000.0;
    }
    const quint16 rawTemperature = readU16(m_parts[2], 6);
    if ((flags & 8U) != 0U && rawTemperature != 0x8000U)
    {
        const int tenths =
            rawTemperature >= 0x8000U ? int(rawTemperature) - 65536 : int(rawTemperature);
        decoded.temperature = tenths / 10.0;
    }
    const bool cellsValid = std::all_of(decoded.cells.begin(), decoded.cells.end(),
                                        [](double value)
                                        {
                                            return std::isfinite(value);
                                        });
    // 标志宣称有效却携带保留无效值的报文视为损坏，不覆盖上一份完整快照。
    if (((flags & 1U) != 0U && !cellsValid) ||
        ((flags & 2U) != 0U && !std::isfinite(decoded.voltage)) ||
        ((flags & 4U) != 0U && !std::isfinite(decoded.current)) ||
        ((flags & 8U) != 0U && !std::isfinite(decoded.temperature)))
    {
        error = QStringLiteral("遥测有效标志与数值不一致");
        return DecodeStatus::InvalidFrame;
    }
    if (cellsValid)
    {
        const auto bounds = std::minmax_element(decoded.cells.begin(), decoded.cells.end());
        decoded.minVoltage = *bounds.first;
        decoded.maxVoltage = *bounds.second;
        decoded.deltaMillivolts = (decoded.maxVoltage - decoded.minVoltage) * 1000.0;
    }
    const bool statusValid = (flags & 0x10U) != 0U;
    const quint16 faults = readU16(metadata, 4);
    decoded.faultGroups[0] = faultState(faults, 0x0003, statusValid && (flags & 1U) != 0U);
    decoded.faultGroups[1] = faultState(faults, 0x001C, statusValid && (flags & 4U) != 0U);
    decoded.faultGroups[2] = faultState(faults, 0x01E0, statusValid && (flags & 8U) != 0U);
    decoded.faultGroups[3] = faultState(faults, 0x1E00, statusValid);
    if (statusValid && (flags & 0x0FU) != 0x0FU)
    {
        decoded.faultGroups[3] = FaultState::Active;
    }
    if (statusValid && metadata.data[6] <= 6)
    {
        // 下位机状态 0..6 对应待机、充电使能、放电使能、故障、恢复、休眠、双路使能。
        decoded.runState = static_cast<RunState>(metadata.data[6] + 1);
    }
    decoded.sequence = sequence;
    decoded.quality = DataQuality::Fresh;
    snapshot = decoded;
    m_hasCompleted = true;
    m_lastCompleteSequence = sequence;
    return DecodeStatus::SnapshotReady;
}

bool CanProtocol::encodeReadRequest(quint8 opcode, quint16 transaction, CanFrame &frame,
                                    QString &error) const
{
    error.clear();
    if (opcode != 1 && opcode != 2)
    {
        error = QStringLiteral("只读命令仅支持 Ping 或立即上报");
        return false;
    }
    CanFrame encoded;
    encoded.identifier = 0x300;
    encoded.length = 8;
    encoded.data[0] = 1;
    encoded.data[1] = opcode;
    encoded.data[2] = quint8(transaction);
    encoded.data[3] = quint8(transaction >> 8);
    frame = encoded;
    return true;
}

bool CanProtocol::decodeReply(const CanFrame &frame, quint8 &opcode, quint16 &transaction,
                              quint8 &result, QString &error) const
{
    error.clear();
    if (!frame.isValid() || frame.extended || frame.identifier != 0x301 || frame.length != 8 ||
        frame.data[0] != 1 || frame.data[4] > 6)
    {
        error = QStringLiteral("CAN 命令应答格式无效");
        return false;
    }
    opcode = frame.data[1];
    transaction = readU16(frame, 2);
    result = frame.data[4];
    return true;
}

} // namespace bms
