#pragma once

#include <QObject>
#include <QString>

#include "ActionConfig.h"

// Turns a FingerAction into real input / processes.
//
// Keystrokes, text and clicks go through ydotool, which talks to the
// ydotoold user daemon; the daemon is what writes the events to
// /dev/uinput (the kernel virtual-input device). That indirection is what
// makes injection work on Wayland without root in this app.
// "command" actions just run through /bin/sh -c, detached.
class InputInjector : public QObject
{
    Q_OBJECT

public:
    explicit InputInjector(QObject *parent = nullptr);

    // Runs one action. Returns a human-readable description of what was
    // sent (for the UI log). Empty for "none"/disabled.
    QString run(const FingerAction &action);

    // Chord like "ctrl+alt+t" -> ydotool key codes ("29:1 56:1 20:1 ...").
    // Empty string if any key name is unknown.
    static QString chordToYdotool(const QString &chord);

signals:
    // Emitted with stderr text when an external tool fails.
    void toolFailed(const QString &message);

private:
    void runTool(const QString &program, const QStringList &arguments,
                 const QString &failureHint);
};
