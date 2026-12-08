# SocketCAN 与 firmware 数据接入

正式程序由 ApplicationController 管理独立 CAN 工作线程。现已接入五节电压、总压、电流、温度、软件运行/告警状态、独立充放电、自动恢复配置与受保护的手动恢复，使用 docs/CAN_PROTOCOL.md 定义的 v1 协议。

| 模块 | 职责 |
| --- | --- |
| CanTransport | 非阻塞 Linux CAN_RAW socket，接口查找/绑定，Qt 接收通知，原始帧收发和错误处理 |
| CanProtocol | 小端定点数编解码，四帧同序号组装、无效值处理、只读请求与应答格式 |
| GaugeProtocol | SOC/SOH同周期分帧、未知值/容量一致性校验、均衡参数与回读 |
| ControlProtocol | 控制字节编码、恢复配置验证、状态与配置修订号组装 |
| BmsBackend | 周期快照/曲线输出、数据超时、自动 Ping、原始帧诊断和能力声明 |
| ApplicationController | 后端线程的生命周期及 UI 信号/槽接线，退出时在工作线程关闭 socket |

## 阅读 SocketCAN 的六个步骤

1. socket(PF_CAN, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, CAN_RAW) 创建 CAN socket。
2. ioctl(SIOCGIFINDEX) 查找接口索引，并检查接口已启用。
3. bind 把 socket 绑定到指定接口。
4. QSocketNotifier 在有数据时通知 receiveFrames；工作线程必须有事件循环。
5. read 取出 can_frame，转换为 CanFrame 并交给协议层。
6. write 提交待发送帧。队列满返回失败，不在底层无界重发。

当前仅支持经典标准/扩展数据帧，电池 v1 协议仅使用标准帧。bus-off 错误会关闭连接并报告。接收每次最多处理 64 帧，原始帧诊断最多每 200ms 刷新 GUI。

## 设备配置与运行

实机已确认使用 can1。ConnectionRequest::bitrate 只描述预设值，本模块不提权、不设置也不读取实际系统速率。应先配置 Linux 接口：

```sh
sudo ip link set can1 down
sudo ip link set can1 type can bitrate 500000 loopback off
sudo ip link set can1 up
DISPLAY=:0 ./bms_host_ui --fullscreen --can-interface can1 --can-bitrate 500000
```

RK 驱动当前实际速率为 498322 bit/s，本次与 STM32 500000 bit/s 的物理互联已测通。重启后需重新配置接口，本次没有设置开机自启。

## 数据与控制边界

- 0x200..0x203 同序号且完整时才发布快照；有效位为假的字段显示“—”。采集异常会显示采样告警。
- 连接后自动发 0x300 Ping，并匹配 0x301 的事务号，超时 2 秒。
- 三秒无完整电池报告则清空数值并插入曲线断点；接口故障立即显示断开，可重新连接。
- CAN 已绑定不代表对端在线；一条原始帧或应答不能代替有效遥测。
- SOC/SOH 与均衡已接入 GaugeProtocol。未标定 SOH 显示未知；均衡须匹配应答和实际回读，运行时每秒Ping续租。
- --demo 模式不启动通信后端。
