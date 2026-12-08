#include "backend/application_controller.h"
#include "backend/can_protocol.h"
#include "backend/control_protocol.h"
#include "backend/gauge_protocol.h"
#include "main_window.h"
#include "pages/trends_page.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QSignalSpy>
#include <QtTest>
#include <cstring>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
// 只在显式指定的接口上注入帧；实体接口必须先由测试环境设为内部回环。
class TestPeer
{
  public:
    explicit TestPeer(const QByteArray &name)
    {
        descriptor = ::socket(PF_CAN, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, CAN_RAW);
        if (descriptor < 0 || name.isEmpty() || name.size() >= IFNAMSIZ)
        {
            return;
        }
        if (qEnvironmentVariableIsSet("BMS_TEST_HW_LOOPBACK"))
        {
            // 禁用发送 socket 的软件回送，接收成功必须经过控制器的内部回环。
            const int loopback = 0;
            if (::setsockopt(descriptor, SOL_CAN_RAW, CAN_RAW_LOOPBACK, &loopback,
                             sizeof(loopback)) < 0)
            {
                return;
            }
        }
        struct ifreq request{};
        std::memcpy(request.ifr_name, name.constData(), name.size());
        if (::ioctl(descriptor, SIOCGIFINDEX, &request) < 0)
        {
            return;
        }
        struct sockaddr_can address{};
        address.can_family = AF_CAN;
        address.can_ifindex = request.ifr_ifindex;
        ready =
            ::bind(descriptor, reinterpret_cast<struct sockaddr *>(&address), sizeof(address)) == 0;
    }
    ~TestPeer()
    {
        if (descriptor >= 0)
        {
            ::close(descriptor);
        }
    }
    bool send()
    {
        struct can_frame frame{};
        frame.can_id = 0x123;
        frame.can_dlc = 3;
        frame.data[0] = 0x11;
        frame.data[1] = 0x22;
        frame.data[2] = 0x33;
        return ::write(descriptor, &frame, sizeof(frame)) == sizeof(frame);
    }
    bool ready = false;
    int descriptor = -1;
};

void capture(bms::MainWindow &window, const QString &name)
{
    const QString directory = qEnvironmentVariable("BMS_TEST_CAPTURE_DIR");
    if (!directory.isEmpty())
    {
        QVERIFY(QDir().mkpath(directory));
        QVERIFY(window.grab().save(QDir(directory).filePath(name + ".png")));
    }
}
} // namespace

class CanIntegrationTests : public QObject
{
    Q_OBJECT
  private slots:
    void initTestCase()
    {
        qApp->setStyle("Fusion");
    }

    void missingInterfaceShowsErrorAndCanRetry()
    {
        bms::MainWindow window;
        bms::ApplicationController controller(window);
        window.setCurrentPage(4);
        window.show();
        auto *input = window.findChild<QLineEdit *>("interfaceName");
        auto *rate = window.findChild<QComboBox *>("bitrate");
        auto *button = window.findChild<QPushButton *>("connectDevice");
        input->setText("no-bms-can");
        rate->setCurrentIndex(3);
        QTRY_VERIFY(button->isEnabled());
        button->click();
        auto *hint = window.findChild<QLabel *>("connectionHint");
        QTRY_VERIFY(hint->text().contains(QStringLiteral("失败")));
        QCOMPARE(button->text(), QStringLiteral("连接设备"));
        QVERIFY(button->isEnabled());
        QCOMPARE(window.findChild<QLabel *>("cellVoltage1")->text(), QStringLiteral("— V"));
        QVERIFY(!window.findChild<QPushButton *>("startBalance")->isEnabled());
        QCOMPARE(window.size(), QSize(1024, 600));
        capture(window, "01-can-error");

        // 周期刷新不能覆盖用户正在编辑的下一次连接配置。
        input->setText("next-can");
        window.setCurrentPage(0);
        window.setCurrentPage(4);
        QCOMPARE(input->text(), QStringLiteral("next-can"));
    }

    void canConnectReceiveDisconnectAndReconnect()
    {
        const QByteArray name = qgetenv("BMS_TEST_CAN_INTERFACE");
        if (name.isEmpty())
        {
            QSKIP("Set BMS_TEST_CAN_INTERFACE to an explicitly prepared vcan interface");
        }
        TestPeer peer(name);
        QVERIFY(peer.ready);
        bms::MainWindow window;
        bms::ApplicationController controller(window);
        window.setCurrentPage(4);
        window.show();
        auto *input = window.findChild<QLineEdit *>("interfaceName");
        auto *rate = window.findChild<QComboBox *>("bitrate");
        auto *button = window.findChild<QPushButton *>("connectDevice");
        auto *hint = window.findChild<QLabel *>("connectionHint");
        auto *status = window.findChild<QLabel *>("connectionStatus");
        input->setText(QString::fromLatin1(name));
        rate->setCurrentIndex(3);
        QTRY_VERIFY(button->isEnabled());
        button->click();
        QTRY_COMPARE(button->text(), QStringLiteral("断开连接"));
        QVERIFY(!input->isEnabled());
        QVERIFY(peer.send());
        QTRY_VERIFY(status->text().contains("RX 1"));
        QTRY_VERIFY(hint->text().contains("11 22 33"));
        QVERIFY(hint->text().contains(QStringLiteral("等待完整电池数据")));
        QVERIFY(window.findChild<QLabel *>("globalDataStatus")->text().contains("CAN"));
        QCOMPARE(window.findChild<QLabel *>("cellVoltage1")->text(), QStringLiteral("— V"));
        QCOMPARE(window.size(), QSize(1024, 600));
        capture(window, "02-can-connected");
        window.setCurrentPage(0);
        capture(window, "03-overview-waiting");
        window.setCurrentPage(4);
        button->click();
        QTRY_COMPARE(button->text(), QStringLiteral("连接设备"));
        QVERIFY(input->isEnabled());
        button->click();
        QTRY_COMPARE(button->text(), QStringLiteral("断开连接"));
        QTRY_VERIFY(status->text().contains("RX 0"));
        QVERIFY(peer.send());
        QTRY_VERIFY(status->text().contains("RX 1"));
    }

    void decoderRequiresCompleteMatchingCycle()
    {
        bms::CanProtocol protocol;
        std::array<bms::CanFrame, 4> cycle;
        for (int index = 0; index < 4; ++index)
        {
            cycle[index].identifier = 0x200 + index;
            cycle[index].length = 8;
            cycle[index].data[0] = 7;
        }
        auto write16 = [](bms::CanFrame &frame, int offset, quint16 value)
        {
            frame.data[offset] = quint8(value);
            frame.data[offset + 1] = quint8(value >> 8);
        };
        for (int index = 0; index < 3; ++index)
        {
            write16(cycle[0], 2 + index * 2, quint16(3600 + index));
        }
        write16(cycle[1], 2, 3603);
        write16(cycle[1], 4, 3604);
        write16(cycle[1], 6, 18010);
        // -1234 mA，-12.3 摄氏度，验证有符号定点数及小端格式。
        cycle[2].data[2] = 0x2E;
        cycle[2].data[3] = 0xFB;
        cycle[2].data[4] = 0xFF;
        cycle[2].data[5] = 0xFF;
        write16(cycle[2], 6, quint16(65536 - 123));
        cycle[3].data[2] = 1;
        cycle[3].data[3] = 0x1F;
        bms::Snapshot snapshot;
        snapshot.voltage = 99;
        QString error;
        for (int index = 0; index < 3; ++index)
        {
            QCOMPARE(protocol.decodeSnapshot(cycle[index], snapshot, error),
                     bms::DecodeStatus::Incomplete);
            QCOMPARE(snapshot.voltage, 99.0);
        }
        QCOMPARE(protocol.decodeSnapshot(cycle[3], snapshot, error),
                 bms::DecodeStatus::SnapshotReady);
        QCOMPARE(snapshot.voltage, 18.010);
        QCOMPARE(snapshot.current, -1.234);
        QCOMPARE(snapshot.temperature, -12.3);
        QCOMPARE(snapshot.cells[4], 3.604);
        QVERIFY(qAbs(snapshot.deltaMillivolts - 4.0) < 0.0001);
        for (const auto &frame : cycle)
        {
            const auto result = protocol.decodeSnapshot(frame, snapshot, error);
            QVERIFY(result != bms::DecodeStatus::SnapshotReady);
        }
        protocol.reset();
        protocol.decodeSnapshot(cycle[0], snapshot, error);
        cycle[1].data[0] = 8;
        QCOMPARE(protocol.decodeSnapshot(cycle[1], snapshot, error), bms::DecodeStatus::Incomplete);
        QCOMPARE(protocol.decodeSnapshot(cycle[3], snapshot, error), bms::DecodeStatus::Incomplete);
    }

    void recoveryConfigRequiresCompleteRevision()
    {
        bms::ControlProtocol protocol;
        bms::ControlStatus status;
        bms::CanFrame state;
        state.identifier = 0x204;
        state.length = 8;
        state.data = {{1, 0x3C, 7, 0, 0x40, 0, 0, 0}};
        QVERIFY(protocol.decode(state, status));
        QVERIFY(status.available);
        QVERIFY(status.mosKnown);
        QVERIFY(!status.configKnown);
        bms::RecoveryConfig config;
        const auto requests = bms::ControlProtocol::configuration(config, 123);
        QCOMPARE(requests.size(), 5);
        QCOMPARE(requests[1].data[6], quint8(0x48)); // -3000 mA = 0xF448
        QCOMPARE(requests[1].data[7], quint8(0xF4));
        std::array<bms::CanFrame, 4> parts;
        for (int index = 0; index < 4; ++index)
        {
            parts[index].identifier = 0x210 + index;
            parts[index].length = 8;
            parts[index].data[0] = 7;
            for (int byte = 0; byte < 4; ++byte)
            {
                parts[index].data[2 + byte] = requests[index].data[4 + byte];
            }
            parts[index].data[6] = 1;
            parts[index].data[7] = 1;
        }
        QVERIFY(!protocol.decode(parts[0], status));
        QVERIFY(!protocol.decode(parts[2], status)); // 缺少分帧不能生成配置。
        QVERIFY(!protocol.decode(parts[3], status));
        for (int index = 0; index < 4; ++index)
        {
            QCOMPARE(protocol.decode(parts[index], status), index == 3);
        }
        QVERIFY(status.configKnown);
        QCOMPARE(status.config.dischargeCurrent, -3.0);
        QCOMPARE(status.config.overvoltage, 3.9);
        auto malformed = state;
        malformed.data[2] = 8;
        malformed.data[1] |= 1U; // 声称开启，但寄存器 bit0 仍为 0。
        QVERIFY(!protocol.decode(malformed, status));
        for (int index = 0; index < 4; ++index)
        {
            QCOMPARE(protocol.decode(parts[index], status), index == 3);
        }
        QVERIFY(!status.chargeEnabled); // 损坏的状态帧不能污染缓存修订号。
        state.data[2] = 8;
        QVERIFY(protocol.decode(state, status));
        QVERIFY(!status.configKnown);
        for (auto frame : parts)
        {
            QVERIFY(!protocol.decode(frame, status));
        }
        QString error;
        config.undervoltage = 4.0;
        QVERIFY(!bms::ControlProtocol::validate(config, error));
        config = bms::RecoveryConfig{};
        config.chargeCurrent = bms::missing();
        QVERIFY(!bms::ControlProtocol::validate(config, error));
    }

    void gaugeAndBalanceDecoderBoundaries()
    {
        bms::GaugeProtocol protocol;
        bms::HealthStatus health;
        bms::CanFrame first, second;
        first.identifier = 0x220;
        first.length = 8;
        first.data = {{7, 0, 0xD2, 4, 0xFF, 0xFF, 13, 1}};
        second.identifier = 0x221;
        second.length = 8;
        second.data = {{7, 0, 0x54, 0x0B, 0xFF, 0xFF, 0, 0}};
        QVERIFY(!protocol.decodeHealth(second, health));
        QVERIFY(!protocol.decodeHealth(first, health));
        second.data[0] = 8;
        QVERIFY(!protocol.decodeHealth(second, health));
        second.data[0] = 7;
        protocol.decodeHealth(first, health);
        QVERIFY(protocol.decodeHealth(second, health));
        QCOMPARE(health.soc, 12.34);
        QVERIFY(std::isnan(health.soh));
        QCOMPARE(health.designMah, 2900.0);
        first.data[6] |= 2;
        first.data[4] = 0x40;
        first.data[5] = 0x1F; // SOH=80%，缺少学习容量必须拒绝。
        protocol.decodeHealth(first, health);
        QVERIFY(!protocol.decodeHealth(second, health));
        second.data[4] = 0x10;
        second.data[5] = 9; // 2320mAh。
        protocol.decodeHealth(first, health);
        QVERIFY(protocol.decodeHealth(second, health));
        QCOMPARE(health.soh, 80.0);
        first.data[2] = 0xFF;
        first.data[3] = 0xFF;
        protocol.decodeHealth(first, health);
        QVERIFY(!protocol.decodeHealth(second, health));
        bms::CanFrame frame;
        frame.identifier = 0x222;
        frame.length = 8;
        frame.data = {{7, 0, 8, 31, 7, 0, 99, 0}};
        bms::BalanceStatus balance;
        QVERIFY(bms::GaugeProtocol::decodeBalance(frame, balance));
        QCOMPARE(balance.actualMask, quint8(8));
        QVERIFY(balance.armed);
        QCOMPARE(balance.transaction, quint16(99));
        frame.data[2] = 3;
        QVERIFY(!bms::GaugeProtocol::decodeBalance(frame, balance));
        frame.data[2] = 0;
        frame.data[4] = 0x80;
        QVERIFY(!bms::GaugeProtocol::decodeBalance(frame, balance));
    }

    void liveSocAndHealthHistory()
    {
        const QString interface = qEnvironmentVariable("BMS_TEST_LIVE_INTERFACE");
        if (interface.isEmpty())
        {
            QSKIP("No live STM32 selected");
        }
        bms::MainWindow window;
        bms::ApplicationController controller(window);
        window.show();
        window.setCurrentPage(2);
        controller.connectDevice({interface, 500000});
        auto *soc = window.findChild<QLabel *>("healthSocValue");
        QTRY_VERIFY_WITH_TIMEOUT(soc->text() != QStringLiteral("— %"), 65000);
        const double value = soc->text().section(' ', 0, 0).toDouble();
        QVERIFY(value >= 0 && value <= 100);
        QVERIFY(window.findChild<QLabel *>("healthSocHint")->text().contains("通用曲线"));
        auto *soh = window.findChild<QLabel *>("healthSohValue");
        if (soh->text() == QStringLiteral("— %"))
        {
            QVERIFY(window.findChild<QLabel *>("healthSohHint")->text().contains("未标定"));
        }
        QTest::qWait(1200);
        capture(window, "live-health-soc");
        window.findChild<QPushButton *>("healthSohButton")->click();
        capture(window, "live-health-soh");
    }

    void liveBalanceStartStop()
    {
        const QString interface = qEnvironmentVariable("BMS_TEST_LIVE_INTERFACE");
        if (interface.isEmpty() || !qEnvironmentVariableIsSet("BMS_TEST_BALANCE_WRITES"))
        {
            QSKIP("Physical balance control not explicitly selected");
        }
        bms::MainWindow window;
        bms::ApplicationController controller(window);
        window.show();
        window.setCurrentPage(1);
        controller.connectDevice({interface, 500000});
        auto *start = window.findChild<QPushButton *>("startBalance");
        auto *stop = window.findChild<QPushButton *>("stopBalance");
        auto *voltage = window.findChild<QDoubleSpinBox *>("balanceStartVoltage");
        auto *delta = window.findChild<QDoubleSpinBox *>("balanceDelta");
        auto *hint = window.findChild<QLabel *>("balanceHint");
        QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 10000);
        // 先验证无泄放的启动/续租，随后只短时开启最高且满足阈值的单路。
        voltage->setValue(3.99);
        delta->setValue(200);
        start->click();
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().contains("均衡已启用"), 10000);
        QTest::qWait(6200);
        QVERIFY(hint->text().contains("均衡已启用"));
        stop->click();
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().startsWith("已停止"), 10000);
        QTRY_VERIFY(start->isEnabled());
        voltage->setValue(3.10);
        delta->setValue(10);
        start->click();
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().startsWith("均衡中"), 10000);
        capture(window, "live-balance-active");
        stop->click();
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().startsWith("已停止"), 10000);
        capture(window, "live-balance-stopped");
        QCOMPARE(window.findChild<QLabel *>("chargeState")->text(), QStringLiteral("已关闭"));
        QCOMPARE(window.findChild<QLabel *>("dischargeState")->text(), QStringLiteral("已关闭"));
    }

    void invalidAcquisitionStaysUnknown()
    {
        bms::CanProtocol protocol;
        bms::Snapshot snapshot;
        QString error;
        for (int index = 0; index < 4; ++index)
        {
            bms::CanFrame frame;
            frame.identifier = 0x200 + index;
            frame.length = 8;
            frame.data[0] = 9;
            if (index == 3)
            {
                frame.data[2] = 1;
                frame.data[3] = 0x10; // 只有状态可报告，采样全部无效。
            }
            const auto result = protocol.decodeSnapshot(frame, snapshot, error);
            if (index == 3)
            {
                QCOMPARE(result, bms::DecodeStatus::SnapshotReady);
            }
        }
        QVERIFY(std::isnan(snapshot.voltage));
        QVERIFY(std::isnan(snapshot.current));
        QVERIFY(std::isnan(snapshot.cells[0]));
        QCOMPARE(snapshot.faultGroups[0], bms::FaultState::Unknown);
        QCOMPARE(snapshot.faultGroups[3], bms::FaultState::Active);
    }

    void liveStm32TelemetryAndPing()
    {
        const QString interface = qEnvironmentVariable("BMS_TEST_LIVE_INTERFACE");
        if (interface.isEmpty())
        {
            QSKIP("No live STM32 interface selected");
        }
        bms::MainWindow window;
        bms::ApplicationController controller(window);
        window.show();
        controller.connectDevice({interface, 500000});
        auto *cell = window.findChild<QLabel *>("cellVoltage1");
        QTRY_VERIFY_WITH_TIMEOUT(cell->text() != QStringLiteral("— V"), 10000);
        const double voltage = cell->text().section(' ', 0, 0).toDouble();
        QVERIFY(voltage > 0.0 && voltage < 6.0);
        auto *hint = window.findChild<QLabel *>("connectionHint");
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().contains(QStringLiteral("双向通信正常")), 10000);
        QTRY_VERIFY(window.trendsPage()->sampleCount() >= 3);
        capture(window, "live-01-overview");
        window.setCurrentPage(1);
        capture(window, "live-02-trends");
        window.setCurrentPage(2);
        capture(window, "live-03-health");
        window.setCurrentPage(3);
        capture(window, "live-04-alarms");
        window.setCurrentPage(4);
        capture(window, "live-05-settings");
        QTRY_VERIFY(window.findChild<QPushButton *>("chargeButton")->isEnabled());
        QVERIFY(window.findChild<QLabel *>("powerCommandHint")->text().contains("状态回读正常"));
        // 实机只检查反馈和配置读取，不点击开启充放电。
        QCOMPARE(window.findChild<QLabel *>("chargeState")->text(), QStringLiteral("已关闭"));
        QTRY_VERIFY(window.findChild<QPushButton *>("startBalance")->isEnabled());
        QVERIFY(window.findChild<QPushButton *>("stopBalance")->isEnabled());
    }

    void liveRecoveryConfigurationRoundTrip()
    {
        const QString interface = qEnvironmentVariable("BMS_TEST_LIVE_INTERFACE");
        if (interface.isEmpty() || !qEnvironmentVariableIsSet("BMS_TEST_CONFIG_WRITES"))
        {
            QSKIP("No live configuration test explicitly selected");
        }
        bms::MainWindow window;
        bms::ApplicationController controller(window);
        window.setCurrentPage(4);
        window.show();
        controller.connectDevice({interface, 500000});
        auto *automatic = window.findChild<QCheckBox *>("automaticRecovery");
        auto *overvoltage = window.findChild<QDoubleSpinBox *>("recoveryOvervoltage");
        auto *apply = window.findChild<QPushButton *>("applyRecovery");
        auto *hint = window.findChild<QLabel *>("recoveryConfigStatus");
        QTRY_VERIFY_WITH_TIMEOUT(automatic->isEnabled(), 10000);
        const bool originalAutomatic = automatic->isChecked();
        const double originalVoltage = overvoltage->value();
        automatic->setChecked(!originalAutomatic);
        overvoltage->setValue(originalVoltage > 3.85 ? 3.85 : 3.90);
        QVERIFY(apply->isEnabled());
        apply->click();
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().contains(QStringLiteral("反馈已确认")), 10000);
        QVERIFY(!apply->isEnabled());
        QCOMPARE(window.findChild<QLabel *>("automaticOverview")->text(),
                 originalAutomatic ? QStringLiteral("已关闭") : QStringLiteral("已启用"));
        capture(window, "live-config-applied");
        automatic->setChecked(originalAutomatic);
        overvoltage->setValue(originalVoltage);
        QVERIFY(apply->isEnabled());
        apply->click();
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().contains(QStringLiteral("反馈已确认")), 10000);
        QVERIFY(!apply->isEnabled());
        QCOMPARE(automatic->isChecked(), originalAutomatic);
        QCOMPARE(overvoltage->value(), originalVoltage);
        QCOMPARE(window.findChild<QLabel *>("chargeState")->text(), QStringLiteral("已关闭"));
        QCOMPARE(window.findChild<QLabel *>("dischargeState")->text(), QStringLiteral("已关闭"));
        capture(window, "live-config-restored");
    }

    void liveLinkLossAndRecovery()
    {
        const QString interface = qEnvironmentVariable("BMS_TEST_LIVE_INTERFACE");
        const QString directory = qEnvironmentVariable("BMS_TEST_CONTROL_DIR");
        if (interface.isEmpty() || directory.isEmpty())
        {
            QSKIP("No external link-loss orchestrator selected");
        }
        bms::MainWindow window;
        bms::ApplicationController controller(window);
        window.show();
        controller.connectDevice({interface, 500000});
        auto *cell = window.findChild<QLabel *>("cellVoltage1");
        QTRY_VERIFY_WITH_TIMEOUT(cell->text() != QStringLiteral("— V"), 10000);
        QFile ready(directory + "/ready");
        QVERIFY(ready.open(QIODevice::WriteOnly));
        ready.close();
        // 外部脚本只关闭 RK 的 CAN 接口，STM32 保护任务继续运行。
        QTRY_COMPARE_WITH_TIMEOUT(cell->text(), QStringLiteral("— V"), 15000);
        capture(window, "live-04-link-loss");
        QFile lost(directory + "/lost");
        QVERIFY(lost.open(QIODevice::WriteOnly));
        lost.close();
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(directory + "/restored"), 15000);
        auto *button = window.findChild<QPushButton *>("connectDevice");
        if (button->text() == QStringLiteral("连接设备"))
        {
            button->click();
        }
        QTRY_VERIFY_WITH_TIMEOUT(cell->text() != QStringLiteral("— V"), 10000);
        capture(window, "live-05-recovered");
    }

    void repeatedWorkerShutdown()
    {
        // 快速开关应用接线层，验证线程退出和通知器释放路径。
        for (int index = 0; index < 10; ++index)
        {
            bms::MainWindow window;
            bms::ApplicationController controller(window);
            controller.connectDevice({QStringLiteral("no-bms-can"), 500000});
        }
    }
};

QTEST_MAIN(CanIntegrationTests)
#include "test_can_integration.moc"
