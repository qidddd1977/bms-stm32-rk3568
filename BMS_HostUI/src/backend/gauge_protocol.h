#pragma once
#include "can_transport.h"

namespace bms
{
class GaugeProtocol
{
  public:
    void reset();
    bool decodeHealth(const CanFrame &frame, HealthStatus &status);
    static bool decodeBalance(const CanFrame &frame, BalanceStatus &status);
    static bool validateBalance(const BalanceRequest &request, QString &error);

  private:
    CanFrame m_healthPart;
    bool m_hasPart = false;
};
} // namespace bms
