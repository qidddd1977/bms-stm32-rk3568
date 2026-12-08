#include "application_controller.h"
#include "bms_backend.h"
#include "main_window.h"
#include <QDebug>

namespace bms
{
ApplicationController::ApplicationController(MainWindow &window, QObject *parent)
    : QObject(parent), m_backend(new BmsBackend)
{
    // 在独立测试或其他入口使用此控制器时，也保证跨线程参数已注册。
    qRegisterMetaType<Snapshot>();
    qRegisterMetaType<TrendSample>();
    qRegisterMetaType<Capabilities>();
    qRegisterMetaType<ConnectionRequest>();
    qRegisterMetaType<BalanceRequest>();
    qRegisterMetaType<CommunicationStatus>();
    qRegisterMetaType<ControlStatus>();
    qRegisterMetaType<RecoveryConfig>();

    m_workerThread.setObjectName(QStringLiteral("BmsCanWorker"));
    m_backend->moveToThread(&m_workerThread);
    connect(&m_workerThread, &QThread::started, m_backend, &BmsBackend::initialize);
    connect(&m_workerThread, &QThread::finished, m_backend, &QObject::deleteLater);
    connect(m_backend, &BmsBackend::snapshotUpdated, &window, &MainWindow::applySnapshot,
            Qt::QueuedConnection);
    connect(m_backend, &BmsBackend::trendSampleReady, &window, &MainWindow::appendSample,
            Qt::QueuedConnection);
    connect(m_backend, &BmsBackend::capabilitiesUpdated, &window, &MainWindow::setCapabilities,
            Qt::QueuedConnection);
    connect(m_backend, &BmsBackend::communicationUpdated, &window,
            &MainWindow::applyCommunicationStatus, Qt::QueuedConnection);
    connect(&window, &MainWindow::connectionRequested, m_backend, &BmsBackend::requestConnection,
            Qt::QueuedConnection);
    connect(&window, &MainWindow::disconnectionRequested, m_backend, &BmsBackend::disconnectDevice,
            Qt::QueuedConnection);
    connect(this, &ApplicationController::startupConnectionRequested, m_backend,
            &BmsBackend::requestConnection, Qt::QueuedConnection);
    connect(&window, &MainWindow::balanceStartRequested, m_backend,
            &BmsBackend::requestBalanceStart, Qt::QueuedConnection);
    connect(&window, &MainWindow::balanceStopRequested, m_backend, &BmsBackend::requestBalanceStop,
            Qt::QueuedConnection);
    connect(&window, &MainWindow::faultResetRequested, m_backend, &BmsBackend::requestFaultReset,
            Qt::QueuedConnection);
    connect(m_backend, &BmsBackend::healthSampleReady, &window, &MainWindow::appendHealthSample,
            Qt::QueuedConnection);
    connect(m_backend, &BmsBackend::controlUpdated, &window, &MainWindow::applyControlStatus,
            Qt::QueuedConnection);
    connect(&window, &MainWindow::chargeRequested, m_backend, &BmsBackend::requestCharge,
            Qt::QueuedConnection);
    connect(&window, &MainWindow::dischargeRequested, m_backend, &BmsBackend::requestDischarge,
            Qt::QueuedConnection);
    connect(&window, &MainWindow::recoveryConfigRequested, m_backend,
            &BmsBackend::requestRecoveryConfig, Qt::QueuedConnection);
    connect(m_backend, &BmsBackend::errorOccurred, this,
            [](const QString &message)
            {
                qWarning().noquote() << "BMS:" << message;
            });
    connect(m_backend, &BmsBackend::commandRejected, this,
            [](const QString &command, const QString &reason)
            {
                qWarning().noquote() << "BMS:" << command << reason;
            });
    m_workerThread.start();
}

ApplicationController::~ApplicationController()
{
    // 在工作线程内关闭 socket，再退出事件循环；避免未结束线程或跨线程释放通知器。
    if (m_workerThread.isRunning())
    {
        QMetaObject::invokeMethod(m_backend, "disconnectDevice", Qt::BlockingQueuedConnection);
        m_workerThread.quit();
        m_workerThread.wait();
    }
}

void ApplicationController::connectDevice(const ConnectionRequest &request)
{
    emit startupConnectionRequested(request);
}
} // namespace bms
