#pragma once
#include <QColor>
#include <QIcon>
#include <QLabel>
#include <QVariant>

namespace bms::ui
{
enum class Icon
{
    Home,
    Cells,
    Heart,
    Alert,
    Settings,
    Battery,
    Trend
};
QIcon icon(Icon kind);
void setRole(QLabel *label, const char *role);
void value(QLabel *label, double reading, const QString &unit, int decimals = 2);

// 绑定 Designer 控件，入参为页面和对象名；名称不一致时立即报错，便于调试。
template <typename Widget> Widget *requireWidget(QWidget *view, const QString &name)
{
    Widget *widget = view->findChild<Widget *>(name);
    if (widget == nullptr)
    {
        qFatal("UI widget missing: %s", qPrintable(name));
    }
    return widget;
}
} // namespace bms::ui
