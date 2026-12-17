#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>

#include <KLocalizedQmlContext>
#include <KLocalizedString>

#include <csignal>
#include <iostream>

#include "ActionConfig.h"
#include "FingerprintService.h"

namespace {

void printUsage()
{
    std::cout << "FprintMacroPad - multi-finger macro pad\n"
                 "\n"
                 "Usage:\n"
                 "  fprint-macro-pad [--config <mappings.json>] [--headless]\n"
                 "  fprint-macro-pad --simulate <finger-name>\n"
                 "  fprint-macro-pad --list-fingers\n"
                 "\n"
                 "  (default)          GUI (Kirigami/QML)\n"
                 "  --headless         listen without a window (Ctrl-C stops)\n"
                 "  --simulate <name>  fire the action for <name> once, no finger needed\n"
                 "  --list-fingers     print enrolled fingers and their actions, then exit\n";
}

volatile std::sig_atomic_t g_quit = 0;
void onSignal(int)
{
    g_quit = 1;
    QCoreApplication::quit();
}

} // namespace

int main(int argc, char *argv[])
{
    QString configPath;
    bool headless = false;
    QString simulateFinger;
    bool listFingers = false;

    // Parse argv directly: QCoreApplication::arguments() is empty until
    // the application object exists, which would silently ignore flags.
    QStringList args;
    for (int i = 0; i < argc; ++i)
        args.append(QString::fromLocal8Bit(argv[i]));
    for (int i = 1; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (arg == QStringLiteral("--headless")) {
            headless = true;
        } else if (arg == QStringLiteral("--config") && i + 1 < args.size()) {
            configPath = args.at(++i);
        } else if (arg == QStringLiteral("--simulate") && i + 1 < args.size()) {
            simulateFinger = args.at(++i);
        } else if (arg == QStringLiteral("--list-fingers")) {
            listFingers = true;
        } else if (arg == QStringLiteral("--help") || arg == QStringLiteral("-h")) {
            printUsage();
            return 0;
        } else {
            std::cerr << "Unknown argument: " << arg.toStdString() << "\n";
            printUsage();
            return 2;
        }
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("fprint-macro-pad"));
    app.setOrganizationName(QStringLiteral("FprintMacroPad"));
    app.setApplicationVersion(QStringLiteral("0.1"));
    KLocalizedString::setApplicationDomain("fprint-macro-pad");

    ActionConfig config(configPath);
    if (!config.load()) {
        std::cerr << "Failed to load config " << config.path().toStdString() << std::endl;
        return 1;
    }

    FingerprintService fingerService(&config);

    if (listFingers) {
        std::cout << "Config: " << config.path().toStdString() << "\n"
                  << "Mode: " << fingerService.modeText().toStdString() << "\n"
                  << "Enrolled fingers:\n";
        for (const QString &finger : fingerService.enrolledFingers()) {
            const FingerAction action = config.actionFor(finger);
            std::cout << "  - " << finger.toStdString() << " -> " << action.type.toStdString()
                      << " '" << action.value.toStdString() << "'"
                      << (action.enabled ? " (enabled)" : " (disabled)") << "\n";
        }
        if (fingerService.enrolledFingers().isEmpty())
            std::cout << "  (none - enroll with fprintd-enroll or KDE System Settings)\n";
        return 0;
    }

    if (!simulateFinger.isEmpty()) {
        std::cout << "Simulating finger '" << simulateFinger.toStdString() << "' against "
                  << config.path().toStdString() << std::endl;
        fingerService.simulateFinger(simulateFinger);
        // Give ydotool/command processes time to report before exiting.
        QTimer::singleShot(1500, &app, &QCoreApplication::quit);
        return app.exec();
    }

    if (headless) {
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
        std::cout << "Headless mode. Config: " << config.path().toStdString() << "\n"
                  << "Mode: " << fingerService.modeText().toStdString() << "\n"
                  << "Press Ctrl-C to stop." << std::endl;
        fingerService.start();
        return app.exec();
    }

    QQmlApplicationEngine engine;
    KLocalization::setupLocalizedContext(&engine);
    engine.rootContext()->setContextProperty(QStringLiteral("fingerService"), &fingerService);
    engine.rootContext()->setContextProperty(QStringLiteral("configPath"), config.path());

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("FprintMacroPad"), QStringLiteral("Main"));
    return app.exec();
}
