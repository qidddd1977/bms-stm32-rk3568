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

// 针对界面边界和关键交互，不测试尚未实现的电池算法或通信逻辑。
class UiTests : public QObject
{
    Q_OBJECT
  private slots:
    void initTestCase()
    {
        qApp->setStyle("Fusion");
        qRegisterMetaType<bms::ConnectionRequest>();
    }
    void navigationAndCanvas()
    {
        bms::MainWindow window;
        window.show();
        QTest::qWait(20);
        QCOMPARE(window.size(), QSize(1024, 600));
        // 样式角色必须在首次显示前就绪，避免总览数值退回默认小字号。
        QCOMPARE(window.findChild<QLabel *>("packVoltageValue")->font().pixelSize(), 34);
        auto buttons = window.findChildren<QPushButton *>();
        for (auto it = buttons.begin(); it != buttons.end();)
        {
            if (!(*it)->property("navigationButton").toBool())
            {
                it = buttons.erase(it);
            }
            else
            {
                ++it;
            }
        }
        QCOMPARE(buttons.size(), 5);
        for (auto *button : buttons)
        {
            QVERIFY(button->height() >= 44);
            QTest::mouseClick(button, Qt::LeftButton);
            QCOMPARE(window.currentPage(), button->property("pageIndex").toInt());
            QVERIFY(button->isChecked());
            int checked = 0;
            for (auto *other : buttons)
            {
                checked += other->isChecked();
            }
            QCOMPARE(checked, 1);
            QVERIFY(!window.grab().isNull());
        }
    }
    void controlRequiresFeedbackAndPreservesHealth()
    {
        bms::MainWindow window;
        auto *charge = window.findChild<QPushButton *>("chargeButton");
        auto *discharge = window.findChild<QPushButton *>("dischargeButton");
        QVERIFY(!charge->isEnabled());
        QVERIFY(!discharge->isEnabled());
        bms::Snapshot snapshot;
        snapshot.quality = bms::DataQuality::Fresh;
        window.applySnapshot(snapshot);
        bms::ControlStatus status;
        status.available = status.mosKnown = status.configKnown = true;
        status.revision = 1;
        status.automatic = true;
        window.applyControlStatus(status);
        QVERIFY(charge->isEnabled());
        QSignalSpy spy(&window, &bms::MainWindow::chargeRequested);
        charge->click();
        QCOMPARE(spy.count(), 1);
        QVERIFY(spy.first().first().toBool());
        // 只发请求不会把已关闭的 MOS 乐观显示为开启。
        QCOMPARE(window.findChild<QLabel *>("chargeState")->text(), QStringLiteral("已关闭"));
        status.pending = true;
        window.applyControlStatus(status);
        QVERIFY(!charge->isEnabled());
        status.pending = false;
        status.chargeEnabled = true;
        window.applyControlStatus(status);
        QCOMPARE(charge->text(), QStringLiteral("关闭充电"));
        auto *threshold = window.findChild<QDoubleSpinBox *>("recoveryOvervoltage");
        QCOMPARE(threshold->value(), 3.90);
        threshold->setValue(3.85);
        window.applyControlStatus(status);
        QCOMPARE(threshold->value(), 3.85); // 周期上报不能覆盖用户尚未提交的输入。
        QVERIFY(window.findChild<QPushButton *>("applyRecovery")->isEnabled());
        status.revision = 2;
        status.config.overvoltage = 3.85;
        window.applyControlStatus(status);
        QVERIFY(!window.findChild<QPushButton *>("applyRecovery")->isEnabled());
        window.findChild<QPushButton *>("recoveryShortcut")->click();
        QCOMPARE(window.currentPage(), 4);
        window.findChild<QPushButton *>("navHealth")->click();
        QCOMPARE(window.currentPage(), 2);
        QVERIFY(window.findChild<QWidget *>("healthPage"));
        snapshot.quality = bms::DataQuality::Stale;
        window.applySnapshot(snapshot);
        QVERIFY(!charge->isEnabled());
        QVERIFY(!window.findChild<QPushButton *>("applyRecovery")->isEnabled());
    }

    void captureControlLayout()
    {
        const QString directory = qEnvironmentVariable("BMS_TEST_CAPTURE_DIR");
        if (directory.isEmpty())
        {
            QSKIP("No layout capture directory selected");
        }
        QVERIFY(QDir().mkpath(directory));
        bms::MainWindow window;
        bms::Snapshot snapshot;
        snapshot.quality = bms::DataQuality::Fresh;
        snapshot.voltage = 18.0;
        snapshot.current = 0.0;
        snapshot.temperature = 25.0;
        snapshot.cells = {{3.60, 3.60, 3.60, 3.60, 3.60}};
        snapshot.runState = bms::RunState::Standby;
        window.applySnapshot(snapshot);
        bms::ControlStatus status;
        status.available = status.mosKnown = status.configKnown = status.automatic = true;
        status.revision = 1;
        window.applyControlStatus(status);
        window.show();
        for (int page : {0, 2, 4})
        {
            window.setCurrentPage(page);
            window.findChild<QLabel *>("globalDataStatus")->setText("布局验证样例 · 非实测");
            QTest::qWait(30);
            QCOMPARE(window.size(), QSize(1024, 600));
            QVERIFY(
                window.grab().save(QDir(directory).filePath(QString("layout-%1.png").arg(page))));
        }
    }

    void healthAndBalanceFeedbackOnly()
    {
        qRegisterMetaType<bms::BalanceRequest>();
        bms::MainWindow window;
        bms::Capabilities capabilities;
        capabilities.soc = capabilities.soh = capabilities.balancing = capabilities.balanceStop =
            true;
        window.setCapabilities(capabilities);
        bms::Snapshot snapshot;
        snapshot.quality = bms::DataQuality::Fresh;
        snapshot.soc = 37.5;
        snapshot.sohHint = "未标定";
        snapshot.socHint = "通用曲线估算";
        snapshot.balanceKnown = true;
        window.applySnapshot(snapshot);
        QCOMPARE(window.findChild<QLabel *>("healthSocValue")->text(), QStringLiteral("37.5 %"));
        QCOMPARE(window.findChild<QLabel *>("healthSohValue")->text(), QStringLiteral("— %"));
        auto *start = window.findChild<QPushButton *>("startBalance");
        auto *stop = window.findChild<QPushButton *>("stopBalance");
        auto *hint = window.findChild<QLabel *>("balanceHint");
        QVERIFY(start->isEnabled());
        QVERIFY(stop->isEnabled());
        QSignalSpy spy(&window, &bms::MainWindow::balanceStartRequested);
        start->click();
        QCOMPARE(spy.count(), 1);
        const auto request = qvariant_cast<bms::BalanceRequest>(spy.first().first());
        QCOMPARE(request.deltaMillivolts, 30.0);
        QCOMPARE(request.minimumVoltage, 3.6);
        for (bool selected : request.channels)
        {
            QVERIFY(selected);
        }
        QVERIFY(hint->text().startsWith("已停止"));
        snapshot.balanceArmed = true;
        snapshot.balancing[3] = true;
        window.applySnapshot(snapshot);
        QVERIFY(hint->text().contains("均衡中"));
        QVERIFY(!start->isEnabled());
        QVERIFY(stop->isEnabled());
        snapshot.balancePending = true;
        window.applySnapshot(snapshot);
        QVERIFY(stop->isEnabled());
        snapshot.balancePending = false;
        snapshot.quality = bms::DataQuality::Stale;
        window.applySnapshot(snapshot);
        QVERIFY(!hint->text().contains("均衡中"));
        QVERIFY(!start->isEnabled());
        QCOMPARE(window.findChild<QLabel *>("healthSocValue")->text(), QStringLiteral("— %"));
    }

    void staleDataCannotLookLive()
    {
        bms::MainWindow window;
        auto *cell = window.findChild<QLabel *>("cellVoltage1");
        QVERIFY(cell);
        QCOMPARE(cell->text(), QStringLiteral("— V"));
        bms::Snapshot snapshot;
        snapshot.quality = bms::DataQuality::Fresh;
        snapshot.cells[0] = 3.712;
        window.applySnapshot(snapshot);
        QCOMPARE(cell->text(), QStringLiteral("3.712 V"));
        snapshot.quality = bms::DataQuality::Stale;
        window.applySnapshot(snapshot);
        QCOMPARE(cell->text(), QStringLiteral("— V"));
        QVERIFY(window.findChild<QLabel *>("globalDataStatus")->text().contains("超时"));
    }
    void pauseFreezesViewportButNotInput()
    {
        bms::MainWindow window;
        auto *page = window.trendsPage();
        bms::TrendSample sample;
        sample.seconds = 1;
        sample.voltage = 18.5;
        QVERIFY(page->appendSample(sample));
        page->setPaused(true);
        sample.seconds = 2;
        QVERIFY(page->appendSample(sample));
        QCOMPARE(page->sampleCount(), 2);
        QCOMPARE(page->displayedEnd(), 1.0);
        page->setPaused(false);
        QCOMPARE(page->displayedEnd(), 2.0);
        QVERIFY(!page->appendSample(sample));
        sample.seconds = bms::missing();
        QVERIFY(!page->appendSample(sample));
        QCOMPARE(page->sampleCount(), 2);
    }
    void plotVisibilitySurvivesNewSamples()
    {
        bms::MainWindow window;
        auto *page = window.trendsPage();
        auto legends = page->view()->findChildren<QPushButton *>();
        for (auto it = legends.begin(); it != legends.end();)
        {
            if (!(*it)->property("legend").toBool())
            {
                it = legends.erase(it);
            }
            else
            {
                ++it;
            }
        }
        QCOMPARE(legends.size(), 7);
        legends[2]->setChecked(false);
        bms::TrendSample sample;
        sample.seconds = 1;
        page->appendSample(sample);
        QVERIFY(!page->cellPlot()->seriesVisible(0));
        QCOMPARE(page->cellPlot()->seriesCount(), 5);
        // NaN 展示为空态，不绘制假 0 电压曲线。
        window.setCurrentPage(1);
        window.show();
        QVERIFY(!page->view()->grab().isNull());
    }
    void noHardwareActionWithoutCapability()
    {
        bms::MainWindow window;
        QVERIFY(!window.findChild<QPushButton *>("startBalance")->isEnabled());
        QVERIFY(!window.findChild<QPushButton *>("resetFault")->isEnabled());
        auto *connectButton = window.findChild<QPushButton *>("connectDevice");
        QVERIFY(!connectButton->isEnabled());
        auto *input = window.findChild<QLineEdit *>("interfaceName");
        input->setText("can0");
        auto *rate = window.findChild<QComboBox *>("bitrate");
        rate->setCurrentIndex(3);
        QVERIFY(!connectButton->isEnabled());
        bms::Capabilities capabilities;
        capabilities.communication = true;
        window.setCapabilities(capabilities);
        QVERIFY(connectButton->isEnabled());
        QSignalSpy spy(&window, &bms::MainWindow::connectionRequested);
        connectButton->click();
        QCOMPARE(spy.count(), 1);
        const auto request = qvariant_cast<bms::ConnectionRequest>(spy.at(0).at(0));
        QCOMPARE(request.interfaceName, QString("can0"));
        QCOMPARE(request.bitrate, 500000);
        capabilities.balancing = true;
        capabilities.faultReset = true;
        window.setCapabilities(capabilities);
        bms::Snapshot preview;
        preview.quality = bms::DataQuality::Preview;
        window.applySnapshot(preview);
        QVERIFY(!window.findChild<QPushButton *>("startBalance")->isEnabled());
        QVERIFY(!window.findChild<QPushButton *>("resetFault")->isEnabled());
    }
};
QTEST_MAIN(UiTests)
#include "test_ui.moc"
