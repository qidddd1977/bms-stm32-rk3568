#include "can_transport.h"

#include <QSocketNotifier>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <linux/can.h>
#include <linux/can/error.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace bms
{
namespace
{
// 限制一次事件处理的帧数，避免总线持续繁忙时占满 Qt 事件循环。
constexpr int ReceiveBatchLimit = 64;

QString systemError(const QString &operation, int errorNumber)
{
    return operation + QStringLiteral("：") + QString::fromLocal8Bit(std::strerror(errorNumber));
}
} // namespace

bool CanFrame::isValid() const
{
    const quint32 maximumIdentifier = extended ? CAN_EFF_MASK : CAN_SFF_MASK;
    return identifier <= maximumIdentifier && length <= data.size();
}

CanTransport::CanTransport(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<bms::CanFrame>("bms::CanFrame");
}

CanTransport::~CanTransport()
{
    // 析构只释放资源，不向可能也正在析构的后端对象发送断连信号。
    releaseSocket();
}

bool CanTransport::isOpen() const
{
    return m_isOpen;
}

void CanTransport::openConnection(const ConnectionRequest &request)
{
    closeConnection();
    const QByteArray interfaceName = request.interfaceName.trimmed().toLocal8Bit();
    if (interfaceName.isEmpty() || interfaceName.size() >= IFNAMSIZ ||
        interfaceName.contains('\0') || request.bitrate <= 0)
    {
        emit errorOccurred(QStringLiteral("CAN 接口名或通信速率无效"));
        return;
    }

    // 第一步：创建 CAN_RAW socket。非阻塞模式保证 read/write 不会卡住界面。
    // CLOEXEC 避免以后启动子进程时泄漏此文件描述符。
    m_socket = ::socket(PF_CAN, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, CAN_RAW);
    if (m_socket < 0)
    {
        failConnection(QStringLiteral("创建 SocketCAN socket 失败"), errno);
        return;
    }

    // 第二步：把 can0 等接口名称转换成内核使用的接口索引。
    struct ifreq interfaceRequest{};
    std::memcpy(interfaceRequest.ifr_name, interfaceName.constData(), interfaceName.size());
    if (::ioctl(m_socket, SIOCGIFINDEX, &interfaceRequest) < 0)
    {
        failConnection(QStringLiteral("查找 CAN 接口失败"), errno);
        return;
    }
    const int interfaceIndex = interfaceRequest.ifr_ifindex;
    if (::ioctl(m_socket, SIOCGIFFLAGS, &interfaceRequest) < 0)
    {
        failConnection(QStringLiteral("读取 CAN 接口状态失败"), errno);
        return;
    }
    if ((interfaceRequest.ifr_flags & IFF_UP) == 0)
    {
        failConnection(QStringLiteral("CAN 接口尚未启用，请先在 Linux 配置并启用接口"), ENETDOWN);
        return;
    }

    // 订阅 bus-off 错误；发生时关闭本地连接，由上层决定恢复策略。
    const can_err_mask_t errorMask = CAN_ERR_BUSOFF;
    if (::setsockopt(m_socket, SOL_CAN_RAW, CAN_RAW_ERR_FILTER, &errorMask, sizeof(errorMask)) < 0)
    {
        failConnection(QStringLiteral("配置 CAN 错误帧订阅失败"), errno);
        return;
    }

    // 第三步：将 socket 绑定到指定接口，后续收发只使用该接口。
    struct sockaddr_can address{};
    address.can_family = AF_CAN;
    address.can_ifindex = interfaceIndex;
    if (::bind(m_socket, reinterpret_cast<const struct sockaddr *>(&address), sizeof(address)) < 0)
    {
        failConnection(QStringLiteral("绑定 CAN 接口失败"), errno);
        return;
    }

    // 第四步：有数据时由 Qt 通知读取，无需 while(1) 轮询或阻塞等待。
    m_readNotifier = new QSocketNotifier(m_socket, QSocketNotifier::Read, this);
    connect(m_readNotifier, &QSocketNotifier::activated, this,
            [this](int)
            {
                receiveFrames();
            });
    m_isOpen = true;
    emit connectionChanged(true);
}

void CanTransport::releaseSocket()
{
    if (m_readNotifier != nullptr)
    {
        m_readNotifier->setEnabled(false);
        // 允许在接收回调内断连，避免直接销毁正在派发事件的通知器。
        m_readNotifier->deleteLater();
        m_readNotifier = nullptr;
    }
    if (m_socket >= 0)
    {
        ::close(m_socket);
        m_socket = -1;
    }
    m_isOpen = false;
}

void CanTransport::closeConnection()
{
    releaseSocket();
    emit connectionChanged(false);
}

void CanTransport::failConnection(const QString &operation, int errorNumber)
{
    // 先关闭资源，再通知上层；错误处理函数可以据此可靠地查询 isOpen()。
    closeConnection();
    emit errorOccurred(systemError(operation, errorNumber));
}

void CanTransport::receiveFrames()
{
    const int activeSocket = m_socket;
    const QSocketNotifier *activeNotifier = m_readNotifier;
    for (int count = 0; count < ReceiveBatchLimit && m_isOpen && m_socket == activeSocket &&
                        m_readNotifier == activeNotifier;
         ++count)
    {
        struct can_frame nativeFrame{};
        // 第五步：从内核接收队列取出一帧，结构体包含 ID、长度和最多 8 字节数据。
        const ssize_t received = ::read(m_socket, &nativeFrame, sizeof(nativeFrame));
        if (received < 0)
        {
            const int errorNumber = errno;
            if (errorNumber == EAGAIN || errorNumber == EWOULDBLOCK)
            {
                return; // 当前队列已读空，等待下一次 Qt 通知。
            }
            if (errorNumber == EINTR)
            {
                continue;
            }
            failConnection(QStringLiteral("接收 CAN 帧失败"), errorNumber);
            return;
        }
        if (received != static_cast<ssize_t>(sizeof(nativeFrame)))
        {
            failConnection(QStringLiteral("接收到不完整的经典 CAN 帧"), EIO);
            return;
        }
        if ((nativeFrame.can_id & CAN_ERR_FLAG) != 0U)
        {
            failConnection(QStringLiteral("CAN 控制器进入 bus-off 状态"), ENETDOWN);
            return;
        }
        if ((nativeFrame.can_id & CAN_RTR_FLAG) != 0U)
        {
            continue; // 当前接口只向业务层交付数据帧，远程请求帧不含采样数据。
        }

        CanFrame frame;
        frame.extended = (nativeFrame.can_id & CAN_EFF_FLAG) != 0U;
        frame.identifier = nativeFrame.can_id & (frame.extended ? CAN_EFF_MASK : CAN_SFF_MASK);
        // 使用 can_dlc 兼容当前 RK3568 Qt 交叉环境所配套的旧 Linux 头文件。
        frame.length = nativeFrame.can_dlc;
        if (!frame.isValid())
        {
            emit errorOccurred(QStringLiteral("收到无效的 CAN 数据长度，已丢弃该帧"));
            continue;
        }
        std::copy_n(nativeFrame.data, frame.length, frame.data.begin());
        emit frameReceived(frame); // 原始字节交给 CanProtocol 解释，不在此计算电池数值。
    }
}

bool CanTransport::sendFrame(const CanFrame &frame)
{
    if (!frame.isValid())
    {
        emit errorOccurred(QStringLiteral("CAN 帧标识符或数据长度无效"));
        return false;
    }
    if (!m_isOpen)
    {
        emit errorOccurred(QStringLiteral("CAN 未连接，无法发送数据"));
        return false;
    }

    struct can_frame nativeFrame{};
    nativeFrame.can_id = frame.identifier | (frame.extended ? CAN_EFF_FLAG : 0U);
    nativeFrame.can_dlc = frame.length;
    std::copy_n(frame.data.begin(), frame.length, nativeFrame.data);

    // 第六步：提交一帧给内核。非阻塞队列满时明确返回失败，不暗中循环重发命令。
    ssize_t written = -1;
    do
    {
        written = ::write(m_socket, &nativeFrame, sizeof(nativeFrame));
    } while (written < 0 && errno == EINTR);
    if (written == static_cast<ssize_t>(sizeof(nativeFrame)))
    {
        return true;
    }

    const int errorNumber = written < 0 ? errno : EIO;
    if (errorNumber == ENETDOWN || errorNumber == ENODEV || errorNumber == EBADF ||
        errorNumber == EIO)
    {
        failConnection(QStringLiteral("CAN 连接异常，发送失败"), errorNumber);
    }
    else
    {
        emit errorOccurred(
            systemError(QStringLiteral("CAN 帧未提交，请检查发送队列或接口状态"), errorNumber));
    }
    return false;
}
} // namespace bms
