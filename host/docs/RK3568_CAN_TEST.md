# RK3568 SocketCAN 整合与板端测试记录（历史）

后续已与 firmware 完成物理 CAN 联调，最新结果见 STM32_RK_CAN_LINK_TEST.md。以下保留原先未接入下位机时的记录。

日期：2026-12-04。范围按用户确认：仅验证 RK3568 上位机；STM32 尚未实现 CAN 电池数据发送，未做外部总线接线测试。

## 整合结果

- ApplicationController 管理独立 CAN 工作线程、跨线程信号和退出清理，main.cpp 只负责启动。
- 设置页可连接/断开接口，显示原始接收帧计数、最近一帧和错误原因。
- CAN 已连接与电池数据有效分开显示；未知协议不会生成电压、电流或曲线读数。
- 保留虚拟机中用户的修改：应用说明“BMS上位机”、删除截图命令行参数。静态布局仍在唯一 main_window.ui，唯一构建入口仍为根 CMakeLists.txt。
- STM32 源码与板端内核/设备树没有修改。SOC/SOH、均衡与复位命令保持未接入状态。

## 编译与运行环境

交叉编译：Ubuntu 虚拟机，GCC 11 AArch64 工具链，Qt 5.12.9 ARM64。
实际运行：RK3568，Linux 6.1.99，Qt 5.15.8 ARM64，屏幕 1024×600。
两个接口驱动均为 rockchip_canfd，can0 对应 fe570000.can，can1 对应 fe580000.can。

请求配置 500000 bit/s 时，驱动实际给出 498322 bit/s，时钟 148500000 Hz；误差约 0.336%。预设值与实际值不应混淆。与外部节点互联时还须验证时序兼容性。

## 已完成测试

| 板端检查 | 结果 |
| --- | --- |
| 原有 UI 测试 | QtTest 报告 7 passed、0 failed |
| can0 的 UI/CAN 集成测试 | 5 passed、0 failed、0 skipped |
| can1 的 UI/CAN 集成测试 | 5 passed、0 failed、0 skipped |
| 两路原生 SocketCAN 本地回送 | 各 4 帧通过：标准帧 0/3/8 字节、扩展帧 8 字节 |
| 无效接口与重试 | 错误能显示，按钮可重新连接 |
| 工作线程快速创建/退出 | 通过，无未结束线程/跨线程通知器警告 |
| 正式程序 | 已部署并在物理屏幕以 1024×600 全屏启动，连接 can0 |

这里的回送测试使用控制器 LOOPBACK 模式与驱动的 local echo：接收 socket 能读取发送帧，TX 计数增加，测试期 RX/TX 错误增量均为 0。该结果验证本机 SocketCAN/驱动发送完成回送与应用/UI 链路。

## 尚未通过或未覆盖的检查

**禁用 CAN_RAW_LOOPBACK 后，两路接收都超时，RX 硬件计数未增加。** 不能据此宣称实体 CAN 接收路径通过，也不能仅凭此断定外部硬件损坏。

未验证外部 CAN_H/CAN_L、收发器、终端电阻和真实对端 ACK。上位机可绑定接口和处理本地回送，物理收发完整验证仍需把 CAN0/CAN1 按硬件说明连接，或连接其他正常 CAN 节点。

电池协议仍未定义：目前没有实测电压、电流、温度、SOC/SOH 或均衡反馈。超时/曲线输出分支已接线，尚未用真实电池协议数据验证。

## 测试结束后的状态

- can0：正常模式、UP，预设 500000 bit/s（驱动实际 498322）。
- can1：DOWN。
- 两路 LOOPBACK 均已关闭。未写入开机启动或永久网络配置。
- 正式程序：/home/linaro/BMS_HostUI/bms_host_ui，日志 board-run.log，进程号保存在 board.pid。
- Linux 虚拟机源工程：/home/floragato/BMS_HostUI。
- 测试文件、日志与备份保存在板端工程 integration-20261204 目录。

```sh
DISPLAY=:0 /home/linaro/BMS_HostUI/bms_host_ui --fullscreen --can-interface can0 --can-bitrate 500000
```

重启后如接口尚未启用，应先按 src/backend/README.md 配置 Linux CAN 接口。--can-bitrate 与设置页预设速率不自动修改或读取系统速率。

> 当前源码目录为 `host/` 与 `firmware/`。文中的旧 Linux 绝对路径和固件归档文件名保留用于对应既有部署、测试记录，当前构建入口见仓库根 README。
