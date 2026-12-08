# 后续业务接入约定

## 单向数据流

```text
SocketCAN / BmsBackend（已接入 firmware CAN v1）
  → Snapshot / TrendSample / 历史记录
  → MainWindow 分发
  → 各页面和图表

控件点击
  → 结构化 request 信号
  → 外部控制器（未来）校验、发送、等待设备确认
  → 新 Snapshot 更新界面
```

业务层与 UI 分离，不在 QWidget 的点击处理函数中直接操作 CAN 或保护状态。这里的请求信号只是用户意图，不意味着执行成功。

## 展示输入

- `applySnapshot(const Snapshot&)`：更新即时读数、数据质量、运行状态及四组故障状态。最高/最低/压差由外部提供，UI 不重复计算保护指标。
- `setCapabilities(const Capabilities&)`：声明算法/控制能力是否已经接入；默认全部关闭。
- `appendSample(const TrendSample&)`：添加含外部秒时间戳的趋势样本。时间必须有限且严格递增；重复和倒序样本会被拒绝。
- `setHealthHistory(soc, soh)`：设置 SOC/SOH 的展示序列，横轴单位秒。序列为空时显示空态，NaN 纵坐标按断线处理。
- `setAlarmHistory(records)`：设置告警历史；时间、描述和恢复状态由外部提供，不由 UI 伪造。

所有 QWidget 调用都应在 GUI 线程。采集线程通过 `Qt::QueuedConnection` 连接这些槽，禁止直接操作子控件。应用已注册快照、趋势样本、请求类型和告警记录序列的元类型。

## 数据质量

| quality | 展示行为 |
| --- | --- |
| Waiting | 数值为 —，状态等待数据，设备控制禁用 |
| Fresh | 展示有效快照；仅已声明能力的设备控制可用 |
| Stale | 标明数据超时，实时数值清空，控制禁用 |
| Disconnected | 标明连接断开，实时数值清空，控制禁用 |
| Preview | 始终标明非实测，可看演示曲线，设备控制禁用 |

超时判定属于外部通信层。UI 不自行推测超时、充放电方向、故障恢复或 SOC/SOH。

图表不会将未知样本填零。若发生数据丢失，请由数据源显式提供 NaN 样本以形成断线；若没有提供丢失样本标记，图表无法判断两个有效点之间是否应该断开。

## 图表与缓冲

- 电池组电压使用左侧 V 轴，电流使用右侧 A 轴；两条曲线可分别显隐。
- 五节电压共用一条 V 轴，使用颜色与线型区分，不为每节单独拉伸比例。
- 暂停只冻结视窗，仍可接受样本；恢复跳回最新时间，不能用暂停来停止保护或采集。
- UI 内存缓冲最多 10000 样本，滚动时保留近 30 分钟。用于实时展示，不是持久化历史数据库。
- 有效数值的实际量程与采样单位需要在协议层统一。UI 约定 V、A、°C、mV、%。

## 输出请求

- `connectionRequested(ConnectionRequest)`：接口名与 bit/s 速率。当前只检查表单完整性，不执行配置。
- `balanceStartRequested(BalanceRequest)`：启动压差、启动电压和勾选的通道。表单非空不等于物理参数合法；外部控制器与下位机仍需校验。
- `balanceStopRequested()`：请求停止均衡，等待设备反馈。
- `faultResetRequested()`：请求故障复位，不直接清除故障标记。

均衡通道勾选框表示“请求选择”，不是设备真实状态；设备返回的 `Snapshot::balancing` 会以均衡状态提示显示。SOC/SOH 与均衡算法当前都没有实现。

## 当前接线

ApplicationController 已连接 MainWindow 与 BmsBackend，并管理 CAN 工作线程。CommunicationStatus 独立报告本地连接、接收计数、原始帧和错误；它不会把 Snapshot 标为 Fresh。当前电池协议为 CAN_PROTOCOL.md 所述 v1，最新物理联调见 STM32_RK_CAN_LINK_TEST.md。此前 RK3568_CAN_TEST.md 为下位机接入前的历史测试记录。
