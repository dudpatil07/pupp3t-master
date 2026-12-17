#include "FingerprintService.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDateTime>
#include <QVariantMap>

#include <iostream>

namespace {
const char *kService = "net.reactivated.Fprint";
const char *kPath = "/net/reactivated/Fprint/Device/0";
const char *kInterface = "net.reactivated.Fprint.Device";
const char *kIntrospectable = "org.freedesktop.DBus.Introspectable";
const int kRestartDelayMs = 350;
} // namespace

FingerprintService::FingerprintService(ActionConfig *config, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_injector(new InputInjector(this))
    , m_restartTimer(new QTimer(this))
    , m_probeTimer(new QTimer(this))
{
    m_restartTimer->setSingleShot(true);
    connect(m_restartTimer, &QTimer::timeout, this, &FingerprintService::restartAttempt);

    m_probeTimer->setSingleShot(true);
    m_probeTimer->setInterval(qMax(500, m_config->probeTimeoutMs()));
    connect(m_probeTimer, &QTimer::timeout, this, &FingerprintService::onProbeTimeout);

    m_device = new QDBusInterface(QString::fromLatin1(kService),
                                  QString::fromLatin1(kPath),
                                  QString::fromLatin1(kInterface),
                                  QDBusConnection::systemBus(),
                                  this);
    m_device->setTimeout(5000);

    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(QString::fromLatin1(kService), QString::fromLatin1(kPath),
                QString::fromLatin1(kInterface), QStringLiteral("VerifyStatus"),
                this, SLOT(onVerifyStatus(QString, bool)));
    bus.connect(QString::fromLatin1(kService), QString::fromLatin1(kPath),
                QString::fromLatin1(kInterface), QStringLiteral("IdentifyStatus"),
                this, SLOT(onIdentifyStatus(QString, bool)));
    bus.connect(QString::fromLatin1(kService), QString::fromLatin1(kPath),
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"),
                this, SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));

    connect(m_injector, &InputInjector::toolFailed, this,
            [this](const QString &message) {
                setStatusText(message);
                appendLog(message);
            });

    if (!m_device->isValid()) {
        setStatusText(tr("Could not connect to fprintd. Is the fingerprint service reachable?"));
    } else {
        setStatusText(tr("Ready. Press Start listening, then tap a finger."));
        detectMode();
    }
    refreshEnrolled();
}

FingerprintService::~FingerprintService()
{
    if (m_running)
        stop();
}

void FingerprintService::setStatusText(const QString &text)
{
    if (m_statusText == text)
        return;
    m_statusText = text;
    Q_EMIT statusTextChanged();
}

void FingerprintService::setLastEvent(const QString &text)
{
    m_lastEvent = text;
    Q_EMIT lastEventChanged();
}

void FingerprintService::appendLog(const QString &text)
{
    const QString line = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"))
        + QStringLiteral("  ") + text;
    std::cout << line.toStdString() << std::endl; // visible in --headless too
    m_log.prepend(line);
    while (m_log.size() > 100)
        m_log.removeLast();
    Q_EMIT logChanged();
}

void FingerprintService::detectMode()
{
    // Ask the service what it offers instead of assuming. fprintd 1.94.x
    // ships VerifyStart only; newer releases add IdentifyStart/IdentifyStatus.
    QDBusInterface introspectable(QString::fromLatin1(kService), QString::fromLatin1(kPath),
                                  QString::fromLatin1(kIntrospectable),
                                  QDBusConnection::systemBus(), this);
    const QDBusReply<QString> reply = introspectable.call(QStringLiteral("Introspect"));
    if (!reply.isValid()) {
        m_mode = Mode::VerifyProbe;
        m_modeText = tr("Verify-probe (introspection failed, assuming no Identify)");
        Q_EMIT modeTextChanged();
        return;
    }
    const QString xml = reply.value();
    if (xml.contains(QStringLiteral("IdentifyStart")) && xml.contains(QStringLiteral("IdentifyStatus"))) {
        m_mode = Mode::Identify;
        m_modeText = tr("Identify (fprintd reports which finger matched)");
    } else {
        m_mode = Mode::VerifyProbe;
        m_modeText = tr("Verify-probe (this fprintd has no Identify; fingers are probed in turn - keep tapping the same finger)");
    }
    Q_EMIT modeTextChanged();
}

void FingerprintService::refreshEnrolled()
{
    if (m_device == nullptr || !m_device->isValid())
        return;
    const QDBusReply<QStringList> reply = m_device->call(QStringLiteral("ListEnrolledFingers"),
                                                          qEnvironmentVariable("USER"));
    if (reply.isValid()) {
        m_enrolledFingers = reply.value();
        Q_EMIT enrolledFingersChanged();
    }
}

void FingerprintService::start()
{
    if (m_running)
        return;
    if (m_device == nullptr || !m_device->isValid()) {
        setStatusText(tr("fprintd is not reachable on the system bus."));
        return;
    }
    refreshEnrolled();
    if (m_enrolledFingers.isEmpty()) {
        setStatusText(tr("No finger enrolled. Enroll fingers first (KDE System Settings or fprintd-enroll, once per finger)."));
        return;
    }
    if (m_mode == Mode::Unknown)
        detectMode();

    setStatusText(tr("Claiming fingerprint device..."));
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
        m_device->asyncCall(QStringLiteral("Claim"), qEnvironmentVariable("USER")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher](QDBusPendingCallWatcher *w) {
                w->deleteLater();
                const QDBusPendingReply<> reply = *w;
                if (reply.isError()) {
                    setStatusText(tr("Claim failed: %1. The device may be busy (for example the lock screen).")
                                      .arg(reply.error().message()));
                    return;
                }
                m_claimed = true;
                m_running = true;
                Q_EMIT runningChanged();
                beginListening();
            });
}

void FingerprintService::beginListening()
{
    if (m_mode == Mode::Identify) {
        setStatusText(tr("Listening (identify). Place any enrolled finger on the sensor."));
        startIdentify();
    } else {
        m_probeIndex = 0;
        setStatusText(tr("Listening (verify-probe %1 of %2). Place finger: %3")
                          .arg(m_probeIndex + 1)
                          .arg(m_enrolledFingers.size())
                          .arg(m_enrolledFingers.constFirst()));
        startVerifyProbe();
    }
}

void FingerprintService::stop()
{
    if (!m_running && !m_claimed)
        return;
    m_running = false;
    m_restartTimer->stop();
    m_probeTimer->stop();
    if (m_claimed) {
        m_device->asyncCall(QStringLiteral("VerifyStop"));
        m_device->asyncCall(QStringLiteral("IdentifyStop"));
        m_device->asyncCall(QStringLiteral("Release"));
        m_claimed = false;
    }
    Q_EMIT runningChanged();
    setStatusText(tr("Stopped."));
}

void FingerprintService::startVerifyProbe()
{
    if (!m_running || m_mode != Mode::VerifyProbe || m_enrolledFingers.isEmpty())
        return;
    m_statusHandled = false;
    const QString finger = m_enrolledFingers.at(m_probeIndex % m_enrolledFingers.size());

    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
        m_device->asyncCall(QStringLiteral("VerifyStart"), finger), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher](QDBusPendingCallWatcher *w) {
                w->deleteLater();
                const QDBusPendingReply<> reply = *w;
                if (reply.isError())
                    setStatusText(tr("VerifyStart failed: %1").arg(reply.error().message()));
            });
    m_probeTimer->start();
}

void FingerprintService::startIdentify()
{
    if (!m_running || m_mode != Mode::Identify)
        return;
    m_statusHandled = false;
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
        m_device->asyncCall(QStringLiteral("IdentifyStart")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher](QDBusPendingCallWatcher *w) {
                w->deleteLater();
                const QDBusPendingReply<> reply = *w;
                if (reply.isError())
                    setStatusText(tr("IdentifyStart failed: %1").arg(reply.error().message()));
            });
}

void FingerprintService::restartAttempt()
{
    if (!m_running)
        return;
    // Device stays claimed for the whole session; only the verify/identify
    // operation is recycled, never Claim/Release per tap (that raced with
    // the sensor in the FprintTap experiments).
    if (m_mode == Mode::Identify) {
        m_device->call(QStringLiteral("IdentifyStop"));
        startIdentify();
    } else {
        m_device->call(QStringLiteral("VerifyStop"));
        startVerifyProbe();
    }
}

void FingerprintService::onProbeTimeout()
{
    if (!m_running || m_mode != Mode::VerifyProbe || m_statusHandled)
        return;
    m_statusHandled = true;
    const QString skipped = m_enrolledFingers.at(m_probeIndex % m_enrolledFingers.size());
    m_probeIndex = (m_probeIndex + 1) % m_enrolledFingers.size();
    setStatusText(tr("No tap while probing %1; moved on to %2. Keep tapping your finger.")
                      .arg(skipped, m_enrolledFingers.at(m_probeIndex)));
    appendLog(tr("probe timeout: skipped %1").arg(skipped));
    m_restartTimer->start(kRestartDelayMs);
}

void FingerprintService::onVerifyStatus(const QString &result, bool success)
{
    Q_UNUSED(success);
    if (!m_running || m_mode != Mode::VerifyProbe)
        return;
    setLastEvent(tr("Sensor result: %1").arg(result));

    if (result == QStringLiteral("verify-retry-scan")) {
        setStatusText(tr("Scan unclear. Place the finger centered and flat."));
        return;
    }
    if (m_statusHandled)
        return;
    m_statusHandled = true;
    m_probeTimer->stop();

    const QString finger = m_enrolledFingers.at(m_probeIndex % m_enrolledFingers.size());
    if (result == QStringLiteral("verify-match")) {
        // probeIndex stays: the most recently successful finger is the
        // best first guess for the next tap.
        dispatchFinger(finger);
    } else {
        m_probeIndex = (m_probeIndex + 1) % m_enrolledFingers.size();
        // Not logged per-tap: with fast repetitive tapping this floods the
        // headless log. The status text still tracks the probe position.
        setStatusText(tr("That tap was not %1. Probing next finger (%2); keep tapping the same finger.")
                          .arg(finger, m_enrolledFingers.at(m_probeIndex)));
    }
    if (m_running)
        m_restartTimer->start(kRestartDelayMs);
}

void FingerprintService::onIdentifyStatus(const QString &result, bool success)
{
    if (!m_running || m_mode != Mode::Identify)
        return;
    setLastEvent(tr("Sensor result: %1").arg(result));

    if (result == QStringLiteral("identify-retry-scan")) {
        setStatusText(tr("Scan unclear. Place the finger centered and flat."));
        return;
    }
    if (m_statusHandled)
        return;
    m_statusHandled = true;

    if ((result == QStringLiteral("identify-match") || success) && !result.isEmpty()
        && result != QStringLiteral("identify-no-match") && result != QStringLiteral("unknown")) {
        dispatchFinger(result);
    } else if (result == QStringLiteral("identify-match") || success) {
        // Matched, but this fprintd build did not name the finger.
        setStatusText(tr("Finger matched but fprintd did not report which one."));
        appendLog(tr("identify-match with no finger name"));
    } else {
        setStatusText(tr("Finger not recognized. Try a centered placement."));
        appendLog(tr("identify no-match"));
    }
    if (m_running)
        m_restartTimer->start(kRestartDelayMs);
}

void FingerprintService::onPropertiesChanged(const QString &interfaceName,
                                             const QVariantMap &changedProperties,
                                             const QStringList &invalidatedProperties)
{
    Q_UNUSED(interfaceName);
    Q_UNUSED(invalidatedProperties);
    const auto it = changedProperties.constFind(QStringLiteral("finger-present"));
    if (it == changedProperties.constEnd())
        return;
    if (it->toBool())
        setStatusText(tr("Finger present..."));
    else if (m_running)
        setStatusText(tr("Waiting for finger..."));
}

void FingerprintService::dispatchFinger(const QString &finger)
{
    const FingerAction action = m_config->actionFor(finger);
    const QString outcome = m_injector->run(action);
    m_matchCount++;
    Q_EMIT matchCountChanged();
    const QString desc = action.enabled && action.type != QStringLiteral("none")
        ? tr("%1 (%2: %3)").arg(finger, action.type, action.value)
        : tr("%1 (no action configured)").arg(finger);
    setLastEvent(tr("Matched %1 -> %2").arg(desc, outcome));
    setStatusText(tr("Finger recognized: %1. %2.").arg(finger, outcome));
    appendLog(tr("%1 -> %2").arg(finger, outcome));
}

QVariantMap FingerprintService::actionFor(const QString &finger) const
{
    const FingerAction action = m_config->actionFor(finger);
    QVariantMap map;
    map.insert(QStringLiteral("finger"), finger);
    map.insert(QStringLiteral("type"), action.type);
    map.insert(QStringLiteral("value"), action.value);
    map.insert(QStringLiteral("enabled"), action.enabled);
    return map;
}

void FingerprintService::setAction(const QString &finger, const QString &type,
                                   const QString &value, bool enabled)
{
    m_config->setActionFor(finger, {type, value, enabled});
}

bool FingerprintService::saveConfig()
{
    const bool ok = m_config->save();
    appendLog(ok ? tr("Saved config to %1").arg(m_config->path())
                 : tr("Saving config FAILED (%1)").arg(m_config->path()));
    return ok;
}

void FingerprintService::testFinger(const QString &finger)
{
    appendLog(tr("test (no finger): %1").arg(finger));
    dispatchFinger(finger);
}

void FingerprintService::simulateFinger(const QString &finger)
{
    dispatchFinger(finger);
}
