#pragma once

#include <QDBusInterface>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>

#include "ActionConfig.h"
#include "InputInjector.h"

// Listens to the fingerprint reader through fprintd (D-Bus) and turns a
// recognized finger into a configured action.
//
// Two backends, chosen by probing the service with Introspect at startup:
//
//  * Identify  - used when the installed fprintd exposes IdentifyStart /
//    IdentifyStatus (fprintd >= 1.95). One session matches any enrolled
//    finger and reports which one.
//  * Verify-probe - fallback for older fprintd (only VerifyStart exists,
//    e.g. 1.94.x): cycle VerifyStart across the enrolled fingers. A match
//    tells us the finger; a no-match (or probe timeout) advances to the
//    next finger. You simply keep tapping the same finger until the probe
//    reaches it. Slower, but works today on this hardware.
//
// There is also a third, root-only path that skips fprintd entirely:
// daemon/fprint-macro-direct.c talks to libfprint directly. See README.md.
class FingerprintService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
    Q_PROPERTY(QString lastEvent READ lastEvent NOTIFY lastEventChanged)
    Q_PROPERTY(QString modeText READ modeText NOTIFY modeTextChanged)
    Q_PROPERTY(QStringList enrolledFingers READ enrolledFingers NOTIFY enrolledFingersChanged)
    Q_PROPERTY(QStringList log READ log NOTIFY logChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY matchCountChanged)

public:
    explicit FingerprintService(ActionConfig *config, QObject *parent = nullptr);
    ~FingerprintService() override;

    bool running() const { return m_running; }
    QString statusText() const { return m_statusText; }
    QString lastEvent() const { return m_lastEvent; }
    QString modeText() const { return m_modeText; }
    QStringList enrolledFingers() const { return m_enrolledFingers; }
    QStringList log() const { return m_log; }
    int matchCount() const { return m_matchCount; }

    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void refreshEnrolled();

    // Config editing from QML (and --simulate from the CLI).
    Q_INVOKABLE QVariantMap actionFor(const QString &finger) const;
    Q_INVOKABLE void setAction(const QString &finger, const QString &type,
                               const QString &value, bool enabled);
    Q_INVOKABLE bool saveConfig();
    Q_INVOKABLE void testFinger(const QString &finger);
    Q_INVOKABLE void simulateFinger(const QString &finger);

signals:
    void runningChanged();
    void statusTextChanged();
    void lastEventChanged();
    void modeTextChanged();
    void enrolledFingersChanged();
    void logChanged();
    void matchCountChanged();

private slots:
    void onVerifyStatus(const QString &result, bool success);
    void onIdentifyStatus(const QString &result, bool success);
    void onPropertiesChanged(const QString &interfaceName,
                             const QVariantMap &changedProperties,
                             const QStringList &invalidatedProperties);
    void restartAttempt();
    void onProbeTimeout();

private:
    enum class Mode { Unknown, Identify, VerifyProbe };

    void setStatusText(const QString &text);
    void setLastEvent(const QString &text);
    void appendLog(const QString &text);
    void detectMode();
    void startVerifyProbe();
    void startIdentify();
    void dispatchFinger(const QString &finger);
    // Claim succeeded: start the first attempt for the chosen mode.
    void beginListening();

    ActionConfig *m_config;
    InputInjector *m_injector;
    QDBusInterface *m_device = nullptr;
    QTimer *m_restartTimer = nullptr;
    QTimer *m_probeTimer = nullptr;

    bool m_running = false;
    bool m_claimed = false;
    bool m_statusHandled = false;
    Mode m_mode = Mode::Unknown;
    int m_probeIndex = 0;

    QString m_statusText = QStringLiteral("Idle");
    QString m_lastEvent;
    QString m_modeText = QStringLiteral("detecting fprintd capabilities...");
    QStringList m_enrolledFingers;
    QStringList m_log;
    int m_matchCount = 0;
};
