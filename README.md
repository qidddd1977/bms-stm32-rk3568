# 五串锂电池管理系统

基于 **STM32F103 + FreeRTOS + BQ76920** 的电池管理固件，配套 **RK3568 + Qt Widgets + SocketCAN** 触屏上位机。

系统采集五节电芯电压、总压、电流和温度，通过 CAN 完成数据上报、通路控制、参数配置与状态回读。电池状态估算、保护和均衡在 STM32 端执行，RK3568 负责监控和交互。

![RK3568 实机总览](docs/images/overview.png)

## 技术栈与模块

| 模块 | 实现 |
| --- | --- |
| 多任务 | FreeRTOS 任务、消息队列、事件组、互斥量、任务通知 |
| 采集与外设 | STM32 HAL、软件 I²C、BQ76920 CRC 校验、UART、DMA 空闲接收、定时器微秒时基 |
| 设备通信 | 经典 CAN、500 kbit/s、自定义遥测与控制协议、事务应答、参数分阶段提交、状态回读 |
| BMS | 故障保护、独立充放电通路许可、自动恢复、SOC 估算、SOH 容量学习、内置被动均衡 |
| 数据保存 | STM32 Flash 双页学习日志、CRC32、提交标记与记录恢复 |
| 上位机 | Qt5 Widgets、Qt Designer、QThread、信号槽、SocketCAN、实时曲线 |
| 开发与调试 | Keil ARMCC、ST-Link、CMake、AArch64 GCC、QtTest |

## 系统结构

```mermaid
flowchart LR
    cells[五节锂离子电芯] --> afe[BQ76920]
    afe <-->|I²C / CRC| mcu[STM32F103 / FreeRTOS]
    mcu <-->|CAN 500 kbit/s| rk[RK3568 / Linux / Qt]
    mcu --> protection[保护 / 通路控制 / 被动均衡]
    mcu --> gauge[SOC / SOH / Flash 学习记录]
    rk --> ui[实时监控 / 趋势 / 告警 / 参数配置]
```

STM32 的 CAN1 对应已接通的 RK Linux `can1` 接口。上位机请求进入下位机保护任务处理，界面通过应答和实际回读确认控制结果。

[查看完整工程流程图](docs/images/flowchart.png)

## 界面与交互

1024×600 横屏，共五个页面，静态布局集中在 `BMS_HostUI/forms/main_window.ui` 中。

| 页面 | 内容 |
| --- | --- |
| 总览 | 五节电压、总压、电流、温度、独立充放电通路控制 |
| 曲线与均衡 | 电流、总压、单体电压趋势及均衡启停 |
| 健康 | SOC、SOH、容量学习状态与健康曲线 |
| 告警 | 当前故障状态与手动恢复入口 |
| 设置 | CAN 接口、通信诊断、自动恢复开关及阈值 |

<details>
<summary>查看实机页面截图</summary>

### 曲线与均衡

![曲线与均衡](docs/images/trends.png)

### SOC / SOH

![健康页](docs/images/health.png)

### 告警

![告警页](docs/images/alarms.png)

### 配置

![设置页](docs/images/settings.png)

</details>

## 工程目录

```text
.
├── BMS_V2/                 STM32 固件
│   ├── Core/               启动、外设配置与中断
│   ├── Drivers/            CMSIS 和 STM32 HAL
│   ├── FreeRTOS/           RTOS 内核与配置
│   ├── User/Drivers/       软件 I²C、BQ76920、CAN
│   ├── User/BMS/           采样、保护、通信、SOC/SOH、均衡
│   ├── User/Task/          任务接线
│   └── MDK-ARM/            Keil 工程
├── BMS_HostUI/             RK3568 Qt 上位机
│   ├── CMakeLists.txt      上位机唯一构建入口
│   ├── forms/              Qt Designer 界面
│   ├── src/backend/        CAN、协议、事务与工作线程
│   ├── src/pages/          页面控制器
│   ├── src/widgets/        曲线绘制与展示组件
│   ├── tests/              UI 与通信集成测试
│   └── docs/               协议、算法、技术文档与测试记录
└── docs/images/            实机截图与流程图
```

下位机当前目录为 `BMS_V2`，Keil 项目及目标沿用 `BMS_V1` 名称。

## 构建与运行

### STM32 固件

1. 在 Keil MDK 打开 `BMS_V2/MDK-ARM/BMS_V1.uvprojx`。
2. 使用 ARMCC 5.06 update 7，安装项目指定的 STM32F1 设备支持包。
3. 构建 `BMS_V1` 目标，经 ST-Link 下载并校验。

学习日志占用最后两个 1 KiB Flash 页 `0x0800F800..0x0800FFFF`，程序 ROM 长度保持 `0xF800`。更新程序时保留日志区，整片擦除会清除学习记录。

### RK3568 上位机

上位机目标为 Linux AArch64、Qt5 Widgets、C++17，使用 CMake 3.16 及以上版本。Ubuntu 开发机需准备 AArch64 编译器与 ARM64 Qt SDK。

```sh
cmake -S BMS_HostUI -B BMS_HostUI/build-rk3568-ui \
  -DCMAKE_BUILD_TYPE=Debug \
  -DBMS_QT_ROOT="$HOME/CROSS_COMPILE/Qt-5.12.9-arm64" \
  -DBMS_BUILD_TESTS=OFF
cmake --build BMS_HostUI/build-rk3568-ui -j4
```

将生成的 `bms_host_ui` 传至 RK3568。在已有桌面会话中配置接口并运行。

```sh
sudo ip link set can1 down
sudo ip link set can1 type can bitrate 500000 loopback off restart-ms 100
sudo ip link set can1 up
DISPLAY=:0 ./bms_host_ui --fullscreen --can-interface can1 --can-bitrate 500000
```

演示界面可使用 `./bms_host_ui --demo --fullscreen`。运行时需要匹配的 Qt 库、平台插件和中文字体。

## 实现与验证范围

- 已完成 STM32 固件构建、ST-Link 下载校验、上位机 ARM64 交叉编译和 RK3568 部署。
- 已实机验证 CAN 遥测、Ping、恢复参数往返、短时单路均衡启停与回读、均衡续租和失联停止。
- SOC 已显示设备估算值。SOH 需要有效容量学习，当前实机保持未标定。
- 算法模拟验证覆盖积分、重复采样、断采、时间回绕、已知容量场景，以及 Flash 日志半写、重载与轮换。
- QtTest 归档汇总为 UI 10 passed，集成检查 12 passed、2 skipped。汇总包含初始化和清理，两项跳过用例依赖独立 vcan 对端及外部断线编排。
- 实际带载充放电、电芯 OCV/电流精度标定、真实 SOH 容量学习与长期均衡温升仍需验证。

设计容量配置约 2900 mAh，采用通用 4.2 V 锂离子 OCV 近似表。现有软件过压保护仍为 4.0 V。自动恢复参数保存在 RAM，重启恢复默认值。均衡路径电阻尚未标定。

## 文档

- [完整上下位机技术文档](BMS_HostUI/docs/technical-document/BMS_上下位机技术文档.md)
- [CAN 协议](BMS_HostUI/docs/CAN_PROTOCOL.md)
- [SOC / SOH / 均衡与验证记录](BMS_HostUI/docs/SOC_SOH_BALANCE.md)
- [充放电与自动恢复](BMS_HostUI/docs/CHARGE_RECOVERY.md)
- [上位机编辑与构建](BMS_HostUI/README.md)
- [第三方组件说明](THIRD_PARTY.md)

截图与测试结论来自 2026-12-07 及之前的归档记录。
