#pragma once
#include "presentation_types.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace bms
{
class SettingsPage : public QObject
{
    Q_OBJECT
  public:
    explicit SettingsPage(QWidget *view);
    void applySnapshot(const Snapshot &snapshot, const Capabilities &capabilities);
    void applyControlStatus(const ControlStatus &status);
    void applyCommunicationStatus(const CommunicationStatus &status);
  signals:
    void connectionRequested(const bms::ConnectionRequest &request);
    void disconnectionRequested();
    void recoveryConfigRequested(const bms::RecoveryConfig &config);

  private:
    void bindWidgets(QWidget *view);
    void connectSignals();
    void updateConnectButton();
    QLineEdit *m_interface;
    QComboBox *m_bitrate;
    QLabel *m_status;
    void loadRecoveryForm();
    RecoveryConfig recoveryForm() const;
    void updateRecoveryActions();
    std::array<QDoubleSpinBox *, 8> m_recoveryFields;
    QCheckBox *m_automatic;
    QLabel *m_recoveryStatus;
    QPushButton *m_applyRecovery;
    QPushButton *m_reloadRecovery;
    ControlStatus m_control;
    bool m_formKnown = false;
    bool m_loading = false;
    bool m_dirty = false;
    bool m_live = false;
    QLabel *m_hint;
    QPushButton *m_connect;
    bool m_backendAvailable = false;
    CommunicationStatus m_communication;
};
} // namespace bms
