#pragma once

#include "presentation_types.h"
#include <QObject>
#include <array>

class QSocketNotifier;

namespace bms
{
// 经典 CAN 数据帧；identifier 不携带 Linux CAN 标志位，长度单位为字节。
struct CanFrame
{
    quint32 identifier = 0;
    bool extended = false;
    quint8 length = 0;
    std::array<quint8, 8> data{};

    bool isValid() const;
};

// Linux SocketCAN 经典数据帧收发；不处理 CAN FD 或远程请求帧。
// socket 和通知器归本对象管理。所有方法应在其所属的 Qt 事件循环线程调用。
class CanTransport : public QObject
{
    Q_OBJECT

  public:
    explicit CanTransport(QObject *parent = nullptr);
    ~CanTransport() override;

    // 仅表示本地 socket 已绑定，不代表 STM32 在线或已返回有效电池数据。
    bool isOpen() const;

    // 非阻塞发送；队列满时返回 false，由调用方决定是否重试。
    // 成功仅代表内核已接受该帧，不能作为设备执行成功的依据。
    bool sendFrame(const bms::CanFrame &frame);

  public slots:
    // 绑定已由 Linux 配置并启用的接口，例如 can0。
    // bitrate 仅作请求参数合法性检查，本层不设置或验证系统实际速率。
    // 实际速率须预先在 Linux 配置；两端应一致。vcan 不需要物理速率。
    void openConnection(const bms::ConnectionRequest &request);
    void closeConnection();

  signals:
    void frameReceived(const bms::CanFrame &frame);
    void connectionChanged(bool connected);
    void errorOccurred(const QString &message);

  private:
    void receiveFrames();
    void releaseSocket();
    void failConnection(const QString &operation, int errorNumber);

    int m_socket = -1;
    QSocketNotifier *m_readNotifier = nullptr;
    bool m_isOpen = false;
};
} // namespace bms

Q_DECLARE_METATYPE(bms::CanFrame)
