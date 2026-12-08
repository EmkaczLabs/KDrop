#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QUrl>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("KDrop"));
    QGuiApplication::setOrganizationName(QStringLiteral("EmkaczLabs"));
    QGuiApplication::setOrganizationDomain(QStringLiteral("github.com"));

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, [] { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);
    engine.loadFromModule("com.github.EmkaczLabs.KDrop", "Main");
    return app.exec();
}
