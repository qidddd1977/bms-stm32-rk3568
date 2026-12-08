#include "gauge_protocol.h"

namespace bms
{
namespace
{
quint16 u16(const CanFrame &frame, int offset)
{
    return quint16(frame.data[offset]) | (quint16(frame.data[offset + 1]) << 8);
}
double optional16(const CanFrame &frame, int offset, double scale)
{
    const quint16 value = u16(frame, offset);
    return value == 0xFFFFU ? missing() : value / scale;
}
} // namespace
void GaugeProtocol::reset()
{
    m_hasPart = false;
}
bool GaugeProtocol::decodeHealth(const CanFrame &frame, HealthStatus &status)
{
    if (!frame.isValid() || frame.extended || frame.length != 8)
    {
        return false;
    }
    if (frame.identifier == 0x220)
    {
        m_healthPart = frame;
        m_hasPart = true;
        return false;
    }
    if (frame.identifier != 0x221 || !m_hasPart)
    {
        return false;
    }
    m_hasPart = false;
    if (u16(frame, 0) != u16(m_healthPart, 0))
    {
        return false;
    }
    HealthStatus decoded;
    decoded.sequence = u16(frame, 0);
    decoded.flags = m_healthPart.data[6];
    decoded.profile = m_healthPart.data[7];
    if (decoded.profile > 1)
    {
        return false;
    }
    decoded.soc = optional16(m_healthPart, 2, 100);
    decoded.soh = optional16(m_healthPart, 4, 100);
    decoded.designMah = optional16(frame, 2, 1);
    decoded.learnedMah = optional16(frame, 4, 1);
    decoded.cycles = optional16(frame, 6, 100);
    const bool configured = (decoded.flags & 4U) != 0;
    const bool socValid = (decoded.flags & 1U) != 0, sohValid = (decoded.flags & 2U) != 0;
    if (configured &&
        (decoded.profile != 1 || !(decoded.designMah >= 100 && decoded.designMah <= 60000)))
    {
        return false;
    }
    if ((socValid && (!configured || !(decoded.soc >= 0 && decoded.soc <= 100))) ||
        (!socValid && std::isfinite(decoded.soc)))
    {
        return false;
    }
    if ((sohValid && (!configured || !(decoded.soh >= 0 && decoded.soh <= 100) ||
                      !(decoded.learnedMah >= decoded.designMah * 0.2 &&
                        decoded.learnedMah <= decoded.designMah * 1.2))) ||
        (!sohValid && std::isfinite(decoded.soh)))
    {
        return false;
    }
    if (sohValid && std::abs(std::min(100.0, decoded.learnedMah * 100.0 / decoded.designMah) -
                             decoded.soh) > 0.1)
    {
        return false;
    }
    status = decoded;
    return true;
}
bool GaugeProtocol::decodeBalance(const CanFrame &frame, BalanceStatus &status)
{
    if (!frame.isValid() || frame.extended || frame.identifier != 0x222 || frame.length != 8 ||
        (frame.data[2] & 0xE0U) || (frame.data[3] & 0xE0U) || (frame.data[4] & 0x80U) ||
        frame.data[5] > 10)
    {
        return false;
    }
    BalanceStatus decoded;
    decoded.sequence = u16(frame, 0);
    decoded.actualMask = frame.data[2];
    decoded.allowedMask = frame.data[3];
    decoded.available = (frame.data[4] & 1U) != 0;
    decoded.known = (frame.data[4] & 2U) != 0;
    decoded.armed = (frame.data[4] & 4U) != 0;
    decoded.storageError = (frame.data[4] & 64U) != 0;
    decoded.reason = frame.data[5];
    decoded.transaction = u16(frame, 6);
    if (decoded.known && decoded.actualMask && (decoded.actualMask & (decoded.actualMask - 1U)))
    {
        return false;
    }
    if (decoded.armed && (!decoded.available || !decoded.allowedMask))
    {
        return false;
    }
    if (decoded.known && decoded.actualMask &&
        (!decoded.armed || !(decoded.actualMask & decoded.allowedMask)))
    {
        return false;
    }
    status = decoded;
    return true;
}
bool GaugeProtocol::validateBalance(const BalanceRequest &request, QString &error)
{
    bool selected = false;
    for (bool channel : request.channels)
    {
        selected |= channel;
    }
    if (!selected || !std::isfinite(request.deltaMillivolts) || request.deltaMillivolts < 10 ||
        request.deltaMillivolts > 200 || !std::isfinite(request.minimumVoltage) ||
        request.minimumVoltage < 3.1 || request.minimumVoltage >= 4.0)
    {
        error = QStringLiteral("请选择通道，压差须为10..200mV，启动电压须为3.10..3.99V");
        return false;
    }
    error.clear();
    return true;
}
} // namespace bms
