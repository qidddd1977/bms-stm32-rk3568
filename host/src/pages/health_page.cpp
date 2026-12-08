#include "health_page.h"
#include "widgets/view_helpers.h"
#include <QButtonGroup>
#include <QPushButton>
#include <algorithm>

namespace bms
{
// view 是 Designer 创建的页面；控制器不创建或持有静态布局。
HealthPage::HealthPage(QWidget *view) : QObject(view)
{
    bindWidgets(view);
    connectSignals(view);
    refreshHistory();
}

// 按 .ui 中的对象名绑定控件；若重命名，应同步更新这里的绑定。
void HealthPage::bindWidgets(QWidget *view)
{
    m_soc = ui::requireWidget<QLabel>(view, "healthSocValue");
    m_soh = ui::requireWidget<QLabel>(view, "healthSohValue");
    m_socHint = ui::requireWidget<QLabel>(view, "healthSocHint");
    m_sohHint = ui::requireWidget<QLabel>(view, "healthSohHint");
    m_history = ui::requireWidget<TrendPlot>(view, "healthPlot");
}

void HealthPage::connectSignals(QWidget *view)
{

    auto *group = new QButtonGroup(this);
    auto *socButton = ui::requireWidget<QPushButton>(view, "healthSocButton");
    auto *sohButton = ui::requireWidget<QPushButton>(view, "healthSohButton");
    group->addButton(socButton);
    group->addButton(sohButton);
    connect(socButton, &QPushButton::clicked, this,
            [this]
            {
                m_showSoc = true;
                refreshHistory();
            });
    connect(sohButton, &QPushButton::clicked, this,
            [this]
            {
                m_showSoc = false;
                refreshHistory();
            });
}

// snapshot 为外部展示快照（V、A、°C、%）；只更新界面，不推导电池业务状态。
void HealthPage::applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities)
{
    const bool valid = readable(snapshot.quality);
    ui::value(m_soc, valid && capabilities.soc ? snapshot.soc : missing(), "%", 1);
    ui::value(m_soh, valid && capabilities.soh ? snapshot.soh : missing(), "%", 1);
    m_socHint->setText(!valid                        ? "等待有效电量数据"
                       : !snapshot.socHint.isEmpty() ? snapshot.socHint
                       : capabilities.soc            ? "电量估算"
                                                     : "等待 STM32 电量数据");
    m_sohHint->setText(!valid                        ? "等待有效健康数据"
                       : !snapshot.sohHint.isEmpty() ? snapshot.sohHint
                       : capabilities.soh            ? "健康估算"
                                                     : "等待 STM32 健康数据");
}

void HealthPage::appendSample(double seconds, double soc, double soh)
{
    if (!std::isfinite(seconds) || (!m_socHistory.isEmpty() && seconds <= m_socHistory.last().x()))
    {
        return;
    }
    m_socHistory.append(QPointF(seconds, soc));
    m_sohHistory.append(QPointF(seconds, soh));
    // 后端每秒给一个点，窗口最多 30 分钟、3600 点；NaN 保留为数据断点。
    while (m_socHistory.size() > 3600 ||
           (m_socHistory.size() > 1 && m_socHistory.first().x() < seconds - 1800))
    {
        m_socHistory.removeFirst();
        m_sohHistory.removeFirst();
    }
    refreshHistory();
}

void HealthPage::setHistory(const QVector<QPointF> &soc, const QVector<QPointF> &soh)
{
    // 接口限定为已排序、最多 10000 点的展示数据，避免 UI 接收无界历史。
    auto clean = [](const QVector<QPointF> &input)
    {
        QVector<QPointF> result;
        for (const auto &point : input)
        {
            if (std::isfinite(point.x()) && (result.isEmpty() || point.x() > result.last().x()))
            {
                result.append(point);
            }
        }
        if (result.size() > 10000)
        {
            result.remove(0, result.size() - 10000);
        }
        return result;
    };
    m_socHistory = clean(soc);
    m_sohHistory = clean(soh);
    refreshHistory();
}

void HealthPage::refreshHistory()
{
    const auto &points = m_showSoc ? m_socHistory : m_sohHistory;
    m_history->setSeries(
        {{m_showSoc ? "SOC" : "SOH", QColor("#315ddb"), Qt::SolidLine, false, true, points}});
    const double end = points.isEmpty() ? 0.0 : points.last().x();
    const int duration =
        points.size() < 2 ? 300 : std::max(60, static_cast<int>(end - points.first().x()));
    m_history->setTimeWindow(end, duration);
}
} // namespace bms
