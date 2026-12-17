#include "ActionConfig.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <iostream>

ActionConfig::ActionConfig(const QString &path)
    : m_path(path.isEmpty() ? defaultPath() : path)
{
}

QString ActionConfig::defaultPath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
        + QStringLiteral("/FprintMacroPad");
    return dir + QStringLiteral("/mappings.json");
}

QHash<QString, FingerAction> ActionConfig::defaultActions()
{
    // The five-finger layout: index = VS Code, middle = Firefox,
    // ring = terminal, thumb = Dolphin, little = close everything.
    // "Close everything" lives in scripts/close-everything.sh (copy the
    // scripts/ folder to ~/.local/share/fprint-macropad/scripts).
    const QString scriptDir = QDir::homePath() + QStringLiteral("/.local/share/fprint-macropad/scripts");
    QHash<QString, FingerAction> actions;
    actions.insert(QStringLiteral("right-index-finger"),
                   {QStringLiteral("command"), QStringLiteral("code \"$HOME\""), true});
    actions.insert(QStringLiteral("right-middle-finger"),
                   {QStringLiteral("command"), QStringLiteral("firefox"), true});
    actions.insert(QStringLiteral("right-ring-finger"),
                   {QStringLiteral("command"), QStringLiteral("konsole"), true});
    actions.insert(QStringLiteral("right-thumb"),
                   {QStringLiteral("command"), QStringLiteral("dolphin"), true});
    actions.insert(QStringLiteral("right-little-finger"),
                   {QStringLiteral("command"), scriptDir + QStringLiteral("/close-everything.sh"), true});
    return actions;
}

bool ActionConfig::load()
{
    QFile file(m_path);
    if (!file.exists()) {
        m_actions = defaultActions();
        save();
        std::cout << "Created default config at " << m_path.toStdString()
                  << " (edit the finger actions, then restart)" << std::endl;
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        std::cerr << "Cannot open config " << m_path.toStdString() << std::endl;
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (doc.isNull()) {
        std::cerr << "Config " << m_path.toStdString() << " is invalid JSON: "
                  << parseError.errorString().toStdString() << std::endl;
        return false;
    }
    const QJsonObject root = doc.object();
    m_probeTimeoutMs = root.value(QStringLiteral("probeTimeoutMs")).toInt(m_probeTimeoutMs);
    const QJsonObject fingers = root.value(QStringLiteral("fingers")).toObject();
    m_actions.clear();
    for (auto it = fingers.constBegin(); it != fingers.constEnd(); ++it) {
        const QJsonObject obj = it.value().toObject();
        FingerAction action;
        action.type = obj.value(QStringLiteral("type")).toString(QStringLiteral("none"));
        action.value = obj.value(QStringLiteral("value")).toString();
        action.enabled = obj.value(QStringLiteral("enabled")).toBool(false);
        m_actions.insert(it.key(), action);
    }
    return true;
}

bool ActionConfig::save() const
{
    QJsonObject fingers;
    for (auto it = m_actions.constBegin(); it != m_actions.constEnd(); ++it) {
        QJsonObject obj;
        obj.insert(QStringLiteral("type"), it.value().type);
        obj.insert(QStringLiteral("value"), it.value().value);
        obj.insert(QStringLiteral("enabled"), it.value().enabled);
        fingers.insert(it.key(), obj);
    }
    QJsonObject root;
    root.insert(QStringLiteral("probeTimeoutMs"), m_probeTimeoutMs);
    root.insert(QStringLiteral("fingers"), fingers);

    const QFileInfo info(m_path);
    QDir().mkpath(info.absolutePath());
    QFile file(m_path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        std::cerr << "Cannot write config " << m_path.toStdString() << std::endl;
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

FingerAction ActionConfig::actionFor(const QString &finger) const
{
    return m_actions.value(finger, FingerAction{});
}

void ActionConfig::setActionFor(const QString &finger, const FingerAction &action)
{
    m_actions.insert(finger, action);
}

QStringList ActionConfig::fingers() const
{
    QStringList list = m_actions.keys();
    list.sort();
    return list;
}
