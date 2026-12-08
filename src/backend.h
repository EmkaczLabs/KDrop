#pragma once

#include <QObject>
#include <QProcess>
#include <QVariantMap>

class Backend final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QVariantMap diagnostics READ diagnostics NOTIFY diagnosticsChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool mock READ mock CONSTANT)

public:
    explicit Backend(bool mock, QObject *parent = nullptr);

    bool busy() const { return m_busy; }
    QVariantMap diagnostics() const { return m_diagnostics; }
    QString error() const { return m_error; }
    bool mock() const { return m_mock; }

    Q_INVOKABLE void requestDiagnostics();
    static QVariantMap parseDiagnostics(const QByteArray &json, bool *ok = nullptr);

Q_SIGNALS:
    void busyChanged();
    void diagnosticsChanged();
    void errorChanged();

private:
    void setBusy(bool busy);
    void setError(const QString &error);

    QProcess m_process;
    QVariantMap m_diagnostics;
    QString m_error;
    bool m_busy = false;
    bool m_mock = false;
};
