# RK3568 BMS Qt Designer UI

本工程只面向 RK3568 / Linux AArch64 / Qt 5 Widgets / 1024×600，现已接入非阻塞 SocketCAN 和独立 CAN 工作线程；已接入 BMS_V2 的五节电池遥测、独立充放电控制与自动恢复配置，SOC/SOH 估算和内置均衡由 STM32 执行，上位机按设备有效性显示结果。

## 编辑界面

在 Qt Creator 打开根目录 `CMakeLists.txt`，双击 **`forms/main_window.ui`** 进入 Designer。
主窗口和五个页面均在这一个 `.ui` 内。通过对象查看器或堆叠控件的切换箭头选择 `pageStack` 中的 `overviewPage`、`trendsPage`、`healthPage`、`alarmsPage`、`settingsPage`。

静态控件、布局、尺寸、间距、初始文本均在 `.ui` 中维护。浅色样式位于根控件 `mainWindow` 的 `styleSheet` 属性，图标位于 `resources/ui.qrc`。
曲线区域提升为 `bms::TrendPlot`，头文件为 `widgets/trend_plot.h`。Designer 显示占位区域，实际曲线在 RK 程序运行时绘制。

## 唯一构建入口

只有根目录一个 `CMakeLists.txt`。默认只有 `bms_host_ui` 一个应用目标，不再提供 `.pro`、独立 toolchain 或桌面预览脚本。
当前虚拟机选择 **RK3568 BMS Qt 5.12.9** 套件，根 CMake 的 `BMS_QT_ROOT` 默认为 `$HOME/CROSS_COMPILE/Qt-5.12.9-arm64`。

```sh
cmake -S /home/floragato/BMS_HostUI -B /home/floragato/BMS_HostUI/build-rk3568-ui -DCMAKE_BUILD_TYPE=Debug
cmake --build /home/floragato/BMS_HostUI/build-rk3568-ui -j4
```

不要在 Kit 中填写 Pango Debian rootfs 作为 Sysroot，也不要再设置已删除的 `CMAKE_TOOLCHAIN_FILE`。make/uic/moc 在虚拟机执行，生成的是 ARM64 程序。
将 `bms_host_ui` 放到板端，在现有桌面会话运行：

```sh
DISPLAY=:0 ./bms_host_ui --fullscreen --can-interface can1 --can-bitrate 500000
DISPLAY=:0 ./bms_host_ui --demo --fullscreen
```

演示模式不启动 CAN 后端，数据明确标为非实测。普通启动可在设置页选择接口并连接/断开；也可用上述参数自动连接。Linux 接口需先配置并启用，界面的“预设速率”不会代替系统速率设置。

收到原始 CAN 帧后，设置页显示接收计数与最近一帧；只有协议解析出有效电池数据后，才会更新电压、电流与曲线。已按 CAN v1 完成四帧组装，未知报文不会被解释为电池读数。协议详见 `docs/CAN_PROTOCOL.md`，最新实机测试详见 `docs/STM32_RK_CAN_LINK_TEST.md`。按用户修改，应用不再提供截图命令行参数；测试可独立保存截图。

## 结构与规范

- `agent.md`：完整工程规范；`AGENTS.md` 为自动读取规范的入口。
- `forms/main_window.ui`：所有静态界面、五个页面和样式。
- `src/main_window.*`：UI 初始化、导航、展示数据分发。
- `src/backend/`：SocketCAN、协议、后端协调器和线程接线层，详见该目录 README。
- `src/pages/`：按页面划分的控制器，只绑定已有控件并处理交互。
- `src/widgets/trend_plot.*`：曲线内容绘制，不构建页面布局。
- `src/presentation_types.h`：数据快照、能力标志和结构化请求。
- `src/preview_data.*`：可选静态演示数据。
- `tests/test_ui.cpp`：可选 RK UI 交互测试。
- `tests/test_can_integration.cpp`：可选 CAN 与 UI 跨线程集成测试，测试接口须显式提供。

使用 4 空格缩进、合理换行、完整控制流大括号和中文关键注释，详见 `agent.md` 与 `.clang-format`。
页面通过 `.ui` 对象名绑定控件，修改名称时须同步修改绑定。UI 只发出请求，执行结果由后续业务层反馈。
不提交 uic 自动生成的头文件、本机 `.user` 配置、设备密码或临时工具。

## 充放电与自动恢复

总览右侧可分别请求开启/关闭充电和放电通路；按钮及状态以 STM32 应答和寄存器回读为准。
设置页勾选自动恢复并编辑电压、电流、温度恢复阈值，点击“应用配置”整组提交。
配置本次运行有效，STM32 重启恢复默认值。关闭自动恢复后可在告警页点击“手动恢复”，仍须满足保护条件。
健康页已接入 SOC/SOH 与健康曲线；未完成真实容量学习时 SOH 仍显示未知。均衡页可下发启停请求，并显示实际回读。
详见 docs/CAN_PROTOCOL.md 与 docs/CHARGE_RECOVERY.md。

## SOC / SOH / 均衡

当前参数：五节4.2V锂离子电芯，2900mAh，BQ76920内置均衡。
静置30秒后显示通用曲线SOC近似初值，随后安时积分。SOH通过符合条件的放电容量学习得到，未学习不填100%。
允许通道只是候选，实际均衡状态以下位机回读为准；停止主机心跳5秒后下位机自动停均衡。
完整算法说明、Flash日志区、真实测试结果与尚未验证的精度边界见 docs/SOC_SOH_BALANCE.md。
