#pragma once

#include "can_transport.h"

namespace bms
{
enum class DecodeStatus
{
    NotConfigured, // 双方 CAN 协议尚未确定。
    InvalidFrame,  // 标识符、长度或负载校验失败。
    Incomplete,    // 暂存分帧数据，尚未形成完整采集周期。
    Ignored,       // 不属于当前设备或不支持的报文。
    SnapshotReady  // 已生成完整且有效的展示快照。
};

// 协议层只解释字节，不操作设备、控件或线程。后续在此集中维护 ID 和缩放规则。
class CanProtocol
{
  public:
    bool isConfigured() const;
    void reset();

    // snapshot 仅在 SnapshotReady 时写入；error 在无效帧或未配置协议时说明原因。
    // 后续需按采集周期/序号组装多帧，不能用单条心跳把整组数据标为 Fresh。
    DecodeStatus decodeSnapshot(const CanFrame &frame, Snapshot &snapshot, QString &error);
    // 只读命令：1=Ping，2=请求立即上报。事务号用于匹配 0x301 应答。
    bool encodeReadRequest(quint8 opcode, quint16 transaction, CanFrame &frame,
                           QString &error) const;
    bool decodeReply(const CanFrame &frame, quint8 &opcode, quint16 &transaction, quint8 &result,
                     QString &error) const;

  private:
    std::array<CanFrame, 4> m_parts;
    int m_nextPart = 0;
    quint16 m_sequence = 0;
    quint16 m_lastCompleteSequence = 0;
    bool m_hasCompleted = false;
};
} // namespace bms
