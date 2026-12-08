#include "backend.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlApplicationEngine>
#include <QDebug>
#include <cstdio>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("KDrop"));
    QGuiApplication::setOrganizationName(QStringLiteral("EmkaczLabs"));
    QGuiApplication::setOrganizationDomain(QStringLiteral("github.com"));

    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption mockOption(QStringLiteral("mock"), QObject::tr("Use deterministic mock diagnostics without accessing hardware."));
    parser.addOption(mockOption);
    parser.process(app);

    Backend backend(parser.isSet(mockOption));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &app,
                     [](const QList<QQmlError> &warnings) {
        for (const auto &warning : warnings)
            qWarning().noquote() << warning.toString();
    });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, [] { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);
    engine.loadFromModule("com.github.EmkaczLabs.KDrop", "Main");
    if (engine.rootObjects().isEmpty())
        return EXIT_FAILURE;
    return app.exec();
}
