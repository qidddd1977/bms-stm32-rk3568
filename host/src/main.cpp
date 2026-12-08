#include "backend/application_controller.h"
#include "main_window.h"
#include "preview_data.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QFontDatabase>
#include <cstdio>
#include <memory>

int main(int argc, char *argv[])
{
    // 本工程仅使用 QWidget 光栅绘制，不依赖 RK 的 GLX / OpenGL 驱动。
    if (!qEnvironmentVariableIsSet("QT_XCB_GL_INTEGRATION"))
    {
        qputenv("QT_XCB_GL_INTEGRATION", "none");
    }
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication app(argc, argv);
    app.setStyle("Fusion"); // 统一 RK Linux 控件外观，页面布局仍由 .ui 管理。
    app.setApplicationName("BmsHostUi");
    app.setApplicationVersion("0.2.0");
    app.setOrganizationName("BMS");
    QFont font;
    const QStringList preferred{"Noto Sans CJK SC", "WenQuanYi Micro Hei", "Microsoft YaHei",
                                "DejaVu Sans"};
    const QStringList installed = QFontDatabase().families();
    for (const auto &family : preferred)
    {
        if (installed.contains(family))
        {
            font.setFamily(family);
            break;
        }
    }
    font.setPixelSize(16);
    app.setFont(font);
    qRegisterMetaType<bms::Snapshot>();
    qRegisterMetaType<bms::TrendSample>();
    qRegisterMetaType<bms::Capabilities>();
    qRegisterMetaType<QVector<QPointF>>();
    qRegisterMetaType<bms::BalanceRequest>();
    qRegisterMetaType<bms::ConnectionRequest>();
    qRegisterMetaType<QVector<bms::AlarmRecord>>();
    QCommandLineParser parser;
    parser.setApplicationDescription("BMS上位机");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"demo", "启用明确标识的静态演示数据"});
    parser.addOption({"fullscreen", "全屏运行，适用于 1024×600 触屏"});
    parser.addOption({"can-interface", "启动时连接已配置的 CAN 接口", "interface"});
    parser.addOption(
        {"can-bitrate", "预设通信速率（须与 Linux 实际配置一致）", "bitrate", "500000"});
    parser.process(app);
    if (parser.isSet("demo") && parser.isSet("can-interface"))
    {
        std::fprintf(stderr, "--demo cannot be combined with --can-interface\n");
        return 2;
    }
    bms::MainWindow window;
    // 演示模式不创建通信后端；正式模式由接线层管理线程和所有信号连接。
    std::unique_ptr<bms::ApplicationController> controller;
    if (!parser.isSet("demo"))
    {
        controller = std::make_unique<bms::ApplicationController>(window);
        if (parser.isSet("can-interface"))
        {
            bool validBitrate = false;
            const int bitrate = parser.value("can-bitrate").toInt(&validBitrate);
            if (!validBitrate || bitrate <= 0)
            {
                std::fprintf(stderr, "Invalid --can-bitrate\n");
                return 2;
            }
            controller->connectDevice({parser.value("can-interface"), bitrate});
        }
    }
    if (parser.isSet("demo"))
    {
        bms::preview::populate(window);
    }
    if (parser.isSet("fullscreen"))
    {
        window.showFullScreen();
    }
    else
    {
        window.show();
    }
    return app.exec();
}
