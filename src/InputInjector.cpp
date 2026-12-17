#include "InputInjector.h"

#include <QHash>
#include <QProcess>
#include <QTimer>

namespace {

// Linux input codes (linux/input-event-codes.h) understood by ydotool.
const QHash<QString, int> &keyCodes()
{
    static const QHash<QString, int> codes = {
        {QStringLiteral("esc"), 1}, {QStringLiteral("escape"), 1},
        {QStringLiteral("1"), 2}, {QStringLiteral("2"), 3}, {QStringLiteral("3"), 4},
        {QStringLiteral("4"), 5}, {QStringLiteral("5"), 6}, {QStringLiteral("6"), 7},
        {QStringLiteral("7"), 8}, {QStringLiteral("8"), 9}, {QStringLiteral("9"), 10},
        {QStringLiteral("0"), 11}, {QStringLiteral("minus"), 12}, {QStringLiteral("-"), 12},
        {QStringLiteral("equal"), 13}, {QStringLiteral("="), 13}, {QStringLiteral("backspace"), 14},
        {QStringLiteral("tab"), 15}, {QStringLiteral("q"), 16}, {QStringLiteral("w"), 17},
        {QStringLiteral("e"), 18}, {QStringLiteral("r"), 19}, {QStringLiteral("t"), 20},
        {QStringLiteral("y"), 21}, {QStringLiteral("u"), 22}, {QStringLiteral("i"), 23},
        {QStringLiteral("o"), 24}, {QStringLiteral("p"), 25},
        {QStringLiteral("["), 26}, {QStringLiteral("]"), 27}, {QStringLiteral("enter"), 28},
        {QStringLiteral("return"), 28}, {QStringLiteral("ctrl"), 29}, {QStringLiteral("control"), 29},
        {QStringLiteral("a"), 30}, {QStringLiteral("s"), 31}, {QStringLiteral("d"), 32},
        {QStringLiteral("f"), 33}, {QStringLiteral("g"), 34}, {QStringLiteral("h"), 35},
        {QStringLiteral("j"), 36}, {QStringLiteral("k"), 37}, {QStringLiteral("l"), 38},
        {QStringLiteral(";"), 39}, {QStringLiteral("'"), 40}, {QStringLiteral("`"), 41},
        {QStringLiteral("backslash"), 43}, {QStringLiteral("\\"), 43},
        {QStringLiteral("shift"), 42}, {QStringLiteral("z"), 44}, {QStringLiteral("x"), 45},
        {QStringLiteral("c"), 46}, {QStringLiteral("v"), 47}, {QStringLiteral("b"), 48},
        {QStringLiteral("n"), 49}, {QStringLiteral("m"), 50}, {QStringLiteral(","), 51},
        {QStringLiteral("."), 52}, {QStringLiteral("/"), 53},
        {QStringLiteral("alt"), 56}, {QStringLiteral("space"), 57},
        {QStringLiteral("f1"), 59}, {QStringLiteral("f2"), 60}, {QStringLiteral("f3"), 61},
        {QStringLiteral("f4"), 62}, {QStringLiteral("f5"), 63}, {QStringLiteral("f6"), 64},
        {QStringLiteral("f7"), 65}, {QStringLiteral("f8"), 66}, {QStringLiteral("f9"), 67},
        {QStringLiteral("f10"), 68}, {QStringLiteral("f11"), 87}, {QStringLiteral("f12"), 88},
        {QStringLiteral("super"), 125}, {QStringLiteral("meta"), 125}, {QStringLiteral("win"), 125},
        {QStringLiteral("home"), 102}, {QStringLiteral("up"), 103}, {QStringLiteral("pageup"), 104},
        {QStringLiteral("left"), 105}, {QStringLiteral("right"), 106}, {QStringLiteral("end"), 107},
        {QStringLiteral("down"), 108}, {QStringLiteral("pagedown"), 109},
        {QStringLiteral("insert"), 110}, {QStringLiteral("delete"), 111},
    };
    return codes;
}

} // namespace

InputInjector::InputInjector(QObject *parent)
    : QObject(parent)
{
}

QString InputInjector::chordToYdotool(const QString &chord)
{
    const QStringList parts = chord.toLower().split(QLatin1Char('+'), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return {};
    QList<int> codes;
    for (const QString &part : parts) {
        const auto it = keyCodes().constFind(part.trimmed());
        if (it == keyCodes().constEnd())
            return {};
        codes.append(it.value());
    }
    QStringList events;
    for (int code : codes)
        events.append(QStringLiteral("%1:1").arg(code));
    for (int i = codes.size() - 1; i >= 0; --i)
        events.append(QStringLiteral("%1:0").arg(codes.at(i)));
    return events.join(QLatin1Char(' '));
}

void InputInjector::runTool(const QString &program, const QStringList &arguments,
                            const QString &failureHint)
{
    auto *process = new QProcess(this);
    process->setProgram(program);
    process->setArguments(arguments);
    connect(process, &QProcess::finished, this,
            [this, process, failureHint](int exitCode, QProcess::ExitStatus status) {
                const QString err = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
                if (exitCode != 0 || status != QProcess::NormalExit) {
                    Q_EMIT toolFailed(tr("%1 failed: %2. %3")
                                          .arg(process->program(),
                                               err.isEmpty() ? QStringLiteral("unknown error") : err,
                                               failureHint));
                }
                process->deleteLater();
            });
    process->start();
}

QString InputInjector::run(const FingerAction &action)
{
    if (!action.enabled || action.type == QStringLiteral("none") || action.value.isEmpty())
        return tr("no action configured");

    if (action.type == QStringLiteral("keys")) {
        const QString events = chordToYdotool(action.value);
        if (events.isEmpty())
            return tr("unknown key in chord '%1'").arg(action.value);
        runTool(QStringLiteral("ydotool"), {QStringLiteral("key"), events},
                tr("Is the ydotool daemon running? systemctl --user start ydotool"));
        return tr("keys %1").arg(action.value);
    }
    if (action.type == QStringLiteral("text")) {
        runTool(QStringLiteral("ydotool"), {QStringLiteral("type"), action.value},
                tr("Is the ydotool daemon running? systemctl --user start ydotool"));
        return tr("typed text (%1 chars)").arg(action.value.size());
    }
    if (action.type == QStringLiteral("click")) {
        const QString value = action.value.toLower();
        const QString code = value == QStringLiteral("right") ? QStringLiteral("0xC1")
            : value == QStringLiteral("middle") ? QStringLiteral("0xC2")
            : value == QStringLiteral("double") ? QStringLiteral("0xC0")
                                                 : QStringLiteral("0xC0");
        runTool(QStringLiteral("ydotool"), {QStringLiteral("click"), code},
                tr("Is the ydotool daemon running? systemctl --user start ydotool"));
        if (value == QStringLiteral("double")) {
            QTimer::singleShot(140, this, [this]() {
                runTool(QStringLiteral("ydotool"), {QStringLiteral("click"), QStringLiteral("0xC0")},
                        tr("Is the ydotool daemon running?"));
            });
        }
        return tr("click %1").arg(action.value);
    }
    if (action.type == QStringLiteral("command")) {
        // Detached /bin/sh -c so a long-lived dev environment is not tied
        // to this process finishing.
        const bool started = QProcess::startDetached(QStringLiteral("/bin/sh"),
                                                     {QStringLiteral("-c"), action.value});
        if (!started) {
            Q_EMIT toolFailed(tr("could not start command: %1").arg(action.value));
            return tr("command failed to start");
        }
        return tr("ran command");
    }
    return tr("unknown action type '%1'").arg(action.type);
}
