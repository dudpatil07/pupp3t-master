#pragma once

#include <QHash>
#include <QString>

// One macro-pad action bound to one enrolled finger.
struct FingerAction {
    // "none" | "keys" | "text" | "command" | "click"
    QString type = QStringLiteral("none");
    QString value;
    bool enabled = false;
};

// JSON mapping file shared by the Qt app and the direct libfprint daemon:
//
// {
//   "probeTimeoutMs": 4000,
//   "fingers": {
//     "right-index-finger":  { "type": "command", "value": "~/dev-env.sh", "enabled": true },
//     "right-middle-finger": { "type": "keys",    "value": "ctrl+alt+l",   "enabled": true },
//     "right-little-finger": { "type": "click",   "value": "left",         "enabled": true }
//   }
// }
//
// Finger keys are the fprintd names ("right-index-finger", ...), which are
// exactly the FpFinger names the direct daemon derives from libfprint.
class ActionConfig
{
public:
    explicit ActionConfig(const QString &path = QString());

    bool load();              // creates defaults on first run
    bool save() const;
    QString path() const { return m_path; }

    int probeTimeoutMs() const { return m_probeTimeoutMs; }
    void setProbeTimeoutMs(int ms) { m_probeTimeoutMs = ms; }

    FingerAction actionFor(const QString &finger) const;
    void setActionFor(const QString &finger, const FingerAction &action);
    QStringList fingers() const;

    // Built-in first-run defaults (see README for the three example roles).
    static QHash<QString, FingerAction> defaultActions();
    static QString defaultPath();

private:
    QString m_path;
    int m_probeTimeoutMs = 4000;
    QHash<QString, FingerAction> m_actions;
};
