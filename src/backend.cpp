#include "backend.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

Backend::Backend(bool mock, QObject *parent)
    : QObject(parent), m_mock(mock)
{
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            setBusy(false);
            setError(tr("Could not start Owly. Install Owly and make sure it is available on PATH."));
        }
    });
    connect(&m_process, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
        setBusy(false);
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            setError(QString::fromLocal8Bit(m_process.readAllStandardError()).trimmed());
            if (m_error.isEmpty())
                setError(tr("Owly diagnostics failed with exit code %1.").arg(exitCode));
            return;
        }
        bool ok = false;
        const auto parsed = parseDiagnostics(m_process.readAllStandardOutput(), &ok);
        if (!ok) {
            setError(tr("Owly returned invalid diagnostic data."));
            return;
        }
        m_diagnostics = parsed;
        Q_EMIT diagnosticsChanged();
        setError({});
    });
}

QVariantMap Backend::parseDiagnostics(const QByteArray &json, bool *ok)
{
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(json, &error);
    const bool valid = error.error == QJsonParseError::NoError && document.isObject();
    if (ok)
        *ok = valid;
    return valid ? document.object().toVariantMap() : QVariantMap{};
}

void Backend::requestDiagnostics()
{
    if (m_busy)
        return;
    setError({});
    if (m_mock) {
        m_diagnostics = {
            {QStringLiteral("hardware"), true},
            {QStringLiteral("status"), QStringLiteral("mock")},
            {QStringLiteral("driver"), QStringLiteral("Mock backend")},
            {QStringLiteral("mode"), QStringLiteral("simulated")},
            {QStringLiteral("issues"), QStringList{tr("Mock data only; no radio was inspected or changed.")}}
        };
        Q_EMIT diagnosticsChanged();
        return;
    }
    setBusy(true);
    m_process.start(QStringLiteral("owly"), {QStringLiteral("doctor"), QStringLiteral("--json")});
}

void Backend::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    Q_EMIT busyChanged();
}

void Backend::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    Q_EMIT errorChanged();
}
