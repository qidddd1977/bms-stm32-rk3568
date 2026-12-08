#include "trends_page.h"
#include "widgets/view_helpers.h"
#include <QButtonGroup>
#include <algorithm>

namespace bms
{
namespace
{
const std::array<QColor, CellCount> CellColors{{QColor("#315ddb"), QColor("#119b8c"),
                                                QColor("#8b63c7"), QColor("#d98a23"),
                                                QColor("#65758c")}};
const std::array<Qt::PenStyle, CellCount> CellStyles{
    {Qt::SolidLine, Qt::DashLine, Qt::DotLine, Qt::DashDotLine, Qt::DashDotDotLine}};
} // namespace

// view 是 Designer 创建的页面；控制器不创建或持有静态布局。
TrendsPage::TrendsPage(QWidget *view) : QObject(view), m_view(view)
{
    bindWidgets(view);
    connectSignals(view);
    applySnapshot(Snapshot{}, Capabilities{});
    refreshPlots();
}

// 按 .ui 中的对象名绑定控件；若重命名，应同步更新这里的绑定。
void TrendsPage::bindWidgets(QWidget *view)
{
    m_pack = ui::requireWidget<TrendPlot>(view, "packPlot");
    m_cells = ui::requireWidget<TrendPlot>(view, "cellPlot");
    m_pause = ui::requireWidget<QPushButton>(view, "pausePlot");
    m_balanceHint = ui::requireWidget<QLabel>(view, "balanceHint");
    m_delta = ui::requireWidget<QDoubleSpinBox>(view, "balanceDelta");
    m_startVoltage = ui::requireWidget<QDoubleSpinBox>(view, "balanceStartVoltage");
    m_mode = ui::requireWidget<QComboBox>(view, "balanceMode");
    m_start = ui::requireWidget<QPushButton>(view, "startBalance");
    m_stop = ui::requireWidget<QPushButton>(view, "stopBalance");

    for (int index = 0; index < CellCount; ++index)
    {
        m_channels[index] =
            ui::requireWidget<QCheckBox>(view, QStringLiteral("balanceChannel%1").arg(index + 1));
    }
}

void TrendsPage::connectSignals(QWidget *view)
{

    // 时间范围与图例仅控制视窗，不影响采集、保护或业务状态。
    auto *rangeGroup = new QButtonGroup(this);
    for (int minutes : {1, 5, 30})
    {
        auto *button =
            ui::requireWidget<QPushButton>(view, QStringLiteral("range%1Button").arg(minutes));
        rangeGroup->addButton(button);
        connect(button, &QPushButton::clicked, this,
                [this, minutes]
                {
                    m_windowSeconds = minutes * 60;
                    refreshPlots();
                });
    }
    const QStringList packNames{"legendVoltage", "legendCurrent"};
    for (int index = 0; index < 2; ++index)
    {
        auto *button = ui::requireWidget<QPushButton>(view, packNames[index]);
        connect(button, &QPushButton::toggled, this,
                [this, index](bool checked)
                {
                    m_packVisible[index] = checked;
                    m_pack->setSeriesVisible(index, checked);
                });
    }
    for (int index = 0; index < CellCount; ++index)
    {
        auto *button =
            ui::requireWidget<QPushButton>(view, QStringLiteral("legendCell%1").arg(index + 1));
        connect(button, &QPushButton::toggled, this,
                [this, index](bool checked)
                {
                    m_cellVisible[index] = checked;
                    m_cells->setSeriesVisible(index, checked);
                });
        connect(m_channels[index], &QCheckBox::toggled, this,
                [this]
                {
                    updateStartAvailability();
                });
    }
    connect(m_pause, &QPushButton::toggled, this, &TrendsPage::setPaused);
    connect(m_start, &QPushButton::clicked, this,
            [this]
            {
                BalanceRequest request;
                request.deltaMillivolts = m_delta->value();
                request.minimumVoltage = m_startVoltage->value();
                for (int index = 0; index < CellCount; ++index)
                {
                    request.channels[index] = m_channels[index]->isChecked();
                }
                // 仅提交用户意图；执行与设备确认交给后续业务层。
                emit balanceStartRequested(request);
            });
    connect(m_stop, &QPushButton::clicked, this, &TrendsPage::balanceStopRequested);
    connect(m_delta, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this]
            {
                updateStartAvailability();
            });
    connect(m_startVoltage, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this]
            {
                updateStartAvailability();
            });
}

// snapshot 为外部展示快照（V、A、°C、%）；只更新界面，不推导电池业务状态。
void TrendsPage::applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities)
{
    const bool enabled = capabilities.balancing && snapshot.quality == DataQuality::Fresh;
    const bool known = snapshot.balanceKnown && snapshot.quality == DataQuality::Fresh;
    m_allowBalance = enabled && !snapshot.balancePending;
    m_balanceArmed = known && snapshot.balanceArmed;
    QStringList activeChannels;
    for (int i = 0; i < CellCount; ++i)
    {
        if (known && snapshot.balancing[i])
        {
            activeChannels.append(QString::number(i + 1));
        }
    }
    const QStringList reasons{"待机",           "压差未达到启动阈值", "低于启动电压",
                              "保护故障已停止", "温度超范围已停止",   "电流条件不满足已停止",
                              "采样超时已停止", "主机离线已停止",     "I2C/回读异常",
                              "轮询间隔",       "均衡硬件未配置"};
    QString hint = !known ? QStringLiteral("等待均衡回读")
                   : !activeChannels.isEmpty()
                       ? QStringLiteral("均衡中：电池 ") + activeChannels.join("/")
                   : snapshot.balanceArmed
                       ? QStringLiteral("均衡已启用 · ") + reasons.value(snapshot.balanceReason)
                       : QStringLiteral("已停止 · ") + reasons.value(snapshot.balanceReason);
    if (snapshot.balancePending)
    {
        hint = QStringLiteral("等待下位机执行确认");
    }
    else if (!snapshot.balanceMessage.isEmpty())
    {
        hint += QStringLiteral("\n") + snapshot.balanceMessage;
    }
    m_balanceHint->setText(hint);
    m_mode->setEnabled(enabled);
    m_delta->setEnabled(enabled);
    m_startVoltage->setEnabled(enabled);
    m_stop->setEnabled(capabilities.balanceStop);
    for (auto *channel : m_channels)
    {
        channel->setEnabled(enabled);
    }
    updateStartAvailability();
}

void TrendsPage::updateStartAvailability()
{
    const bool anyChannel = std::any_of(m_channels.begin(), m_channels.end(),
                                        [](QCheckBox *box)
                                        {
                                            return box->isChecked();
                                        });
    // 只检查表单完整性；阈值是否合法、设备是否允许操作由后续业务层判定。
    m_start->setEnabled(m_allowBalance && !m_balanceArmed && anyChannel && m_delta->value() > 0 &&
                        m_startVoltage->value() > 0);
}

bool TrendsPage::appendSample(const TrendSample &sample)
{
    if (!std::isfinite(sample.seconds) ||
        (!m_samples.isEmpty() && sample.seconds <= m_samples.last().seconds))
    {
        return false;
    }
    m_samples.append(sample);
    // UI 缓冲上限：30 分钟 / 最多 10000 点。暂停仅冻结视窗，不停止接收样本。
    // 暂停时为冻结视窗保留已有数据，恢复时一次重建；内存始终有硬上限。
    while (m_samples.size() > 10000 ||
           (!m_paused && m_samples.size() > 1 && m_samples.first().seconds < sample.seconds - 1800))
    {
        m_samples.removeFirst();
    }
    if (!m_paused)
    {
        m_displayedEnd = sample.seconds;
        refreshPlots();
    }
    return true;
}

void TrendsPage::clearSamples()
{
    m_samples.clear();
    m_displayedEnd = 0;
    refreshPlots();
}
void TrendsPage::setPaused(bool paused)
{
    m_paused = paused;
    m_pause->setChecked(paused);
    m_pause->setText(paused ? "继续滚动" : "暂停滚动");
    if (!paused && !m_samples.isEmpty())
    {
        m_displayedEnd = m_samples.last().seconds;
    }
    refreshPlots();
}

void TrendsPage::refreshPlots()
{
    QVector<PlotSeries> pack(2), cells(CellCount);
    pack[0] = {"总电压", QColor("#315ddb"), Qt::SolidLine, false, m_packVisible[0], {}};
    pack[1] = {"电流", QColor("#c77915"), Qt::DashLine, true, m_packVisible[1], {}};
    for (int i = 0; i < CellCount; ++i)
    {
        cells[i] = {QStringLiteral("电池 %1").arg(i + 1),
                    CellColors[i],
                    CellStyles[i],
                    false,
                    m_cellVisible[i],
                    {}};
    }
    for (const auto &sample : m_samples)
    {
        pack[0].points.append({sample.seconds, sample.voltage});
        pack[1].points.append({sample.seconds, sample.current});
        for (int i = 0; i < CellCount; ++i)
        {
            cells[i].points.append({sample.seconds, sample.cells[i]});
        }
    }
    m_pack->setSeries(pack);
    m_cells->setSeries(cells);
    m_pack->setTimeWindow(m_displayedEnd, m_windowSeconds);
    m_cells->setTimeWindow(m_displayedEnd, m_windowSeconds);
}
} // namespace bms
