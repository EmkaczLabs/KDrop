#include "backend.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

Backend::Backend(bool mock, QObject *parent)
    : QObject(parent), m_mock(mock)
{
    m_timeoutTimer.setSingleShot(true);
    connect(&m_timeoutTimer, &QTimer::timeout, this, [this] {
        if (m_process.state() == QProcess::NotRunning)
            return;
        m_timedOut = true;
        m_process.terminate();
        QTimer::singleShot(1000, this, [this] {
            if (m_process.state() != QProcess::NotRunning)
                m_process.kill();
        });
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeoutTimer.stop();
            setBusy(false);
            setError(tr("Could not start Owly. Install Owly and make sure it is available on PATH."));
        }
    });
    connect(&m_process, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
        m_timeoutTimer.stop();
        setBusy(false);
        if (m_timedOut) {
            m_timedOut = false;
            setError(tr("Owly diagnostics timed out. You can try again."));
            return;
        }
        if (exitStatus != QProcess::NormalExit) {
            m_diagnostics.clear();
            Q_EMIT diagnosticsChanged();
            setError(tr("Owly diagnostics did not exit normally."));
            return;
        }
        const QByteArray output = m_process.readAllStandardOutput();
        bool ok = false;
        const auto parsed = parseDiagnostics(output, &ok);
        if (!hasUsableDiagnosticReport(exitStatus, exitCode, output) || !ok) {
            m_diagnostics.clear();
            Q_EMIT diagnosticsChanged();
            setError(QString::fromLocal8Bit(m_process.readAllStandardError()).trimmed());
            if (m_error.isEmpty())
                setError(tr("Owly returned invalid diagnostic data (exit code %1).").arg(exitCode));
            return;
        }
        m_diagnostics = parsed;
        Q_EMIT diagnosticsChanged();
        if (exitCode == 0) {
            setError({});
        } else {
            const auto details = QString::fromLocal8Bit(m_process.readAllStandardError()).trimmed();
            setError(details.isEmpty()
                         ? tr("Owly returned a diagnostic report but indicates the adapter is not ready (exit code %1).")
                               .arg(exitCode)
                         : details);
        }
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

bool Backend::hasUsableDiagnosticReport(QProcess::ExitStatus status, int exitCode, const QByteArray &output)
{
    Q_UNUSED(exitCode);
    bool ok = false;
    parseDiagnostics(output, &ok);
    return status == QProcess::NormalExit && ok;
}

void Backend::requestDiagnostics()
{
    if (m_busy)
        return;
    setError({});
    if (!m_diagnostics.isEmpty()) {
        m_diagnostics.clear();
        Q_EMIT diagnosticsChanged();
    }
    if (m_mock) {
        m_diagnostics = {
            // Mock mode has not inspected this machine, so report an unknown
            // hardware state instead of claiming a supported adapter exists.
            {QStringLiteral("hardware"), QVariant{}},
            {QStringLiteral("status"), QStringLiteral("mock")},
            {QStringLiteral("driver"), QStringLiteral("Mock backend")},
            {QStringLiteral("mode"), QStringLiteral("simulated")},
            {QStringLiteral("issues"), QStringList{tr("Mock data only; no radio was inspected or changed.")}}
        };
        Q_EMIT diagnosticsChanged();
        return;
    }
    setBusy(true);
    m_timedOut = false;
    m_process.start(QStringLiteral("owly"), {QStringLiteral("doctor"), QStringLiteral("--json")});
    m_timeoutTimer.start(15000);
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
