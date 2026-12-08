#pragma once
#include "can_transport.h"

namespace bms
{
// 控制扩展与既有遥测解码分离，所有报文固定 8 字节、标准 ID、小端。
class ControlProtocol
{
  public:
    static bool validate(const RecoveryConfig &config, QString &error);
    static CanFrame command(quint8 opcode, quint16 transaction, qint16 first = 0,
                            qint16 second = 0);
    static QVector<CanFrame> configuration(const RecoveryConfig &config, quint16 transaction);
    bool decode(const CanFrame &frame, ControlStatus &status);
    void reset();

  private:
    ControlStatus m_status;
    std::array<CanFrame, 4> m_parts;
    int m_nextPart = 0;
};
} // namespace bms
