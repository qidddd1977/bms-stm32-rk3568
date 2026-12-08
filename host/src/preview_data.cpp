#include "preview_data.h"
#include "main_window.h"
#include <algorithm>
#include <cmath>

namespace bms::preview
{
void populate(MainWindow &window)
{
    TrendSample sample;
    for (int i = 0; i <= 600; ++i)
    {
        sample.seconds = i * 0.5;
        sample.voltage = 0;
        for (int cell = 0; cell < CellCount; ++cell)
        {
            sample.cells[cell] =
                3.72 + (cell - 2) * 0.004 + 0.003 * std::sin(i / 65.0 + cell * 0.2);
            sample.voltage += sample.cells[cell];
        }
        sample.current = -1.8 + 0.4 * std::sin(i / 45.0) + (i > 160 && i < 330 ? 0.7 : 0.0);
        window.appendSample(sample);
    }
    Snapshot s;
    s.quality = DataQuality::Preview;
    s.voltage = sample.voltage;
    s.current = sample.current;
    s.cells = sample.cells;
    s.temperature = 27.6;
    s.minVoltage = *std::min_element(s.cells.begin(), s.cells.end());
    s.maxVoltage = *std::max_element(s.cells.begin(), s.cells.end());
    s.deltaMillivolts = (s.maxVoltage - s.minVoltage) * 1000;
    s.runState = RunState::Discharging;
    // SOC/SOH/均衡保持不可用；没有用演示值冒充尚未实现的算法。
    window.applySnapshot(s);
}
} // namespace bms::preview
