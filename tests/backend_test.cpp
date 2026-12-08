#include "../src/backend.h"

#include <QTest>

class BackendTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void mockDiagnosticsDoNotClaimHardwareWasChecked()
    {
        Backend backend(true);
        backend.requestDiagnostics();

        QVERIFY(backend.mock());
        QVERIFY(!backend.busy());
        QCOMPARE(backend.diagnostics().value(QStringLiteral("mode")).toString(), QStringLiteral("simulated"));
        QVERIFY(!backend.diagnostics().value(QStringLiteral("hardware")).isValid());
        QCOMPARE(backend.diagnostics().value(QStringLiteral("issues")).toStringList().size(), 1);
    }

    void parsesOwlyDiagnosticObject()
    {
        bool ok = false;
        const auto result = Backend::parseDiagnostics(
            R"({"hardware":true,"mode":"exclusive","issues":["Wi-Fi will pause"]})", &ok);
        QVERIFY(ok);
        QCOMPARE(result.value(QStringLiteral("hardware")).toBool(), true);
        QCOMPARE(result.value(QStringLiteral("mode")).toString(), QStringLiteral("exclusive"));
        QCOMPARE(result.value(QStringLiteral("issues")).toStringList(), QStringList{QStringLiteral("Wi-Fi will pause")});
    }

    void rejectsMalformedOrNonObjectJson()
    {
        bool ok = true;
        QVERIFY(Backend::parseDiagnostics("{broken", &ok).isEmpty());
        QVERIFY(!ok);
        QVERIFY(Backend::parseDiagnostics("[]", &ok).isEmpty());
        QVERIFY(!ok);
    }

    void retainsValidReportWhenOwlySignalsNotReady()
    {
        const QByteArray json = R"({"hardware":false,"missing":["wireless adapter"]})";
        QVERIFY(Backend::hasUsableDiagnosticReport(QProcess::NormalExit, 0, json));
        QVERIFY(Backend::hasUsableDiagnosticReport(QProcess::NormalExit, 1, json));
        QVERIFY(!Backend::hasUsableDiagnosticReport(QProcess::CrashExit, 1, json));
        QVERIFY(!Backend::hasUsableDiagnosticReport(QProcess::NormalExit, 1, "invalid"));
    }
};

QTEST_GUILESS_MAIN(BackendTest)
#include "backend_test.moc"
