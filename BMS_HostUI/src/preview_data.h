#pragma once
namespace bms
{
class MainWindow;
}
namespace bms::preview
{
// 仅通过 --demo 显式启用的静态设计样本，不代表设备、算法或通信实现。
void populate(MainWindow &window);
} // namespace bms::preview
