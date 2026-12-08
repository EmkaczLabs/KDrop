#include "../../src/platform/notifications.h"

#include <QTest>

using KDrop::Platform::sanitizeNotificationText;

class NotificationSanitizerTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void flattensControlsAndLineSeparators()
    {
        const QString input = QStringLiteral("A\u0000B\u001fC\u007fD\u0085E\u009fF\r\nG\tH\u2028I\u2029J");
        QCOMPARE(sanitizeNotificationText(input), QStringLiteral("A B C D E F G H I J"));
    }

    void replacesBidiFormattingControls()
    {
        const QString input = QStringLiteral("A\u061cB\u200eC\u200fD\u202aE\u202bF\u202cG\u202dH\u202eI\u2066J\u2067K\u2068L\u2069M\u206aN\u206fO");
        const QString expected = QStringLiteral("A\ufffdB\ufffdC\ufffdD\ufffdE\ufffdF\ufffdG\ufffdH\ufffdI\ufffdJ\ufffdK\ufffdL\ufffdM\ufffdN\ufffdO");
        QCOMPARE(sanitizeNotificationText(input), expected);
    }

    void retainsOrdinaryUnicodeAndEmojiSequences()
    {
        const QString text = QString::fromUtf8("Hello 👩‍💻 Καλημέρα مرحبا");
        QCOMPARE(sanitizeNotificationText(text), text);
    }

    void boundsLengthWithoutSplittingSurrogatePairs()
    {
        QCOMPARE(sanitizeNotificationText(QString::fromUtf8("abc🙂XYZ"), 6), QString::fromUtf8("abc🙂…"));
        const QString shortBound = sanitizeNotificationText(QString::fromUtf8("ab🙂"), 4);
        QCOMPARE(shortBound, QString::fromUtf8("ab…"));
        QCOMPARE(shortBound.size(), qsizetype(3));
        QCOMPARE(sanitizeNotificationText(QStringLiteral("text"), 0), QString{});
        QCOMPARE(sanitizeNotificationText(QStringLiteral("text"), -1), QString{});
    }
};

QTEST_GUILESS_MAIN(NotificationSanitizerTest)
#include "notifications_sanitizer_test.moc"
