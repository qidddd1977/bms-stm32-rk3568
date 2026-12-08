#pragma once

#include "presentation_types.h"
#include <QObject>
#include <QThread>

namespace bms
{
class MainWindow;
class BmsBackend;

// 应用接线层：管理 CAN 工作线程，将展示数据与 UI 请求连接到后端。
class ApplicationController : public QObject
{
    Q_OBJECT
  public:
    explicit ApplicationController(MainWindow &window, QObject *parent = nullptr);
    ~ApplicationController() override;
    void connectDevice(const ConnectionRequest &request);

  signals:
    void startupConnectionRequested(const bms::ConnectionRequest &request);

  private:
    QThread m_workerThread;
    BmsBackend *m_backend;
};
} // namespace bms
