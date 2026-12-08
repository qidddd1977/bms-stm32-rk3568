> 本文件保留当时版本的实现/测试记录；当前 SOC/SOH 与均衡状态以 SOC_SOH_BALANCE.md 为准。

# STM32 firmware 与 RK3568 真实 CAN 联调记录

日期：2026-12-04。下位机工程 D:/BMS/firmware；上位机工程 D:/BMS/host。

## 完成结果

已通过 ST-Link 将新固件烧录到 STM32F103，下载后校验成功。最终再次通过 Hot Plug 读回镜像，与交付 BIN 的 SHA256 完全一致。
RK3568 已运行新版全屏上位机，接收五节电压、总压、电流、温度、现有软件运行/告警状态，曲线随实测数据更新。
实测接线对应 Linux **can1**（fe580000.can），不是 can0。本次正常通信模式未开启 LOOPBACK，遥测接收的本地回送标志为 0。

## 保留的框架与修改范围

- 保留原 HAL、FreeRTOS 任务、任务优先级、保护状态机和采集换算算法。
- Bms_SendTask 周期发送四帧同序号遥测；Bms_CanReceiveTask 处理 Ping/立即上报及错误应答，没有新增另一套任务框架。
- CAN 队列和互斥量初始化移到原发送任务中；接收任务等待初始化完成，删除启动时只发一次的测试帧。
- 采集任务增加一致快照发布，AFE 读取函数只增加成功有效位，不改换算过程。采集失败/过期不会被当成有效零值。
- 接收任务栈从 64 调到 192 words；FreeRTOS 堆从 8KB 调到 10KB，并开启栈余量查询，保证通信任务有余量。
- 保护任务只增加只读状态 getter。没有通过 CAN 写 MOS、均衡或故障复位。
- 上位机实现 CAN v1 组帧、定点数解码、自动 Ping、曲线更新及断连清空/重连。
- 原 Keil 工程和目标名称仍为 BMS_V1，文件位于 firmware/MDK-ARM/BMS_V1.uvprojx；并未修改 D:/BMS/BMS_V1。

## 编译、内存与下载

下位机：ARM Compiler 5.06 update 7，0 errors / 0 warnings。
Program Size：Code=32828，RO-data=728，RW-data=280，ZI-data=14544。STM32 为 64KB Flash / 20KB RAM，镜像 BIN 33836 字节。
ST-Link 识别目标电压约 3.25V；原 Flash 全部 65536 字节已备份为 stm32-original-flash.bin。
本次仅写入固件镜像涉及的 Flash 页，没有修改读保护或选项字节。
运行诊断：最小剩余 FreeRTOS 堆 2120 字节；发送任务最小剩余栈 394 words，接收任务 132 words。一次发送失败发生于主动断链测试，恢复后的连续检查未再出现链路错误。

上位机：GCC 11 AArch64 / Qt 5.12.9 交叉编译通过，RK 实际运行 Qt 5.15.8。
名义 CAN 速率 500000 bit/s；RK 驱动实际 498322 bit/s。以此配置与 STM32 正常模式实测通过。

## 测试证据

| 检查 | 结果 |
| --- | --- |
| 原有 UI 测试 | 7 passed，0 failed |
| 协议和实机测试 | 7 passed，0 failed，2 项环境相关测试跳过 |
| 实机 Ping 与接口断链/重连专项 | 4 passed，0 failed，0 skipped |
| Ping、立即上报 | STM32 返回正确事务号及成功应答 |
| 版本错误、不支持命令 | 分别返回结果 1 / 2，没有执行硬件控制 |
| 四帧组装 | 缺帧/混序号不发布，重复周期不重复发布，负电流/负温度解码通过 |
| 无效采样 | 显示未知值和采集异常，不生成假零或假正常 |
| 真实接口断开/恢复 | 清空实时读数；恢复接口并重新连接后自动恢复真实数据 |
| 最终 Flash 读回 | 与交付 BIN 完全一致 |

跳过的两项分别是：未选择虚拟 CAN 环境的受控虚拟接口测试；未启用外部断链脚本的恢复测试。后一项已单独通过外部脚本执行（loss-recovery-tests.txt），不是将跳过当作通过。
接口关闭触发了 Network is down，走“断开并清空”路径；纯静默对端的 3 秒超时分支没有在本次实机中单独暂停采集验证。

30 秒连续物理检查：118 个完整上报周期，472 帧遥测，序号缺口 0，无效采样周期 0，本地回送遥测 0。
发送 10 次 Ping，收到 10 次应答，往返 0.86～1.40ms。
RK 计数增量：RX 482、TX 10，RX/TX 错误和 RX 丢包增量均为 0。

该段最后一份实测值：单体 [3.577, 3.574, 3.582, 3.637, 3.589] V，总压 17.961 V，电流 0.0 A，温度 31.0℃。数值随实际采样变化。

## 文件与运行

- 固件：BMS_V2_CAN.hex / BMS_V2_CAN.bin；原固件备份：stm32-original-flash.bin。
- 协议：CAN_PROTOCOL.md。原始日志与截图见 validation 目录。
- RK 程序：/home/linaro/BMS_HostUI/bms_host_ui；PID 保存在 board.pid，日志 board-run.log。
- 运行参数：--fullscreen --can-interface can1 --can-bitrate 500000。
- 本次未设置开机自启；重启后如 CAN 接口未启用，应先按 README 配置 Linux can1。

SOC/SOH、均衡和远程故障复位仍未实现。本次验证通信与展示，不替代对既有电池保护算法的完整验证。

补充只读请求检查：在上一周期结束后请求立即上报，新周期在 39.83ms 内完整到达；长度不足的请求返回结果 1。

> 当前源码目录为 `host/` 与 `firmware/`。文中的旧 Linux 绝对路径和固件归档文件名保留用于对应既有部署、测试记录，当前构建入口见仓库根 README。
