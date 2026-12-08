#include "../../src/platform/notifications.h"

#include <QTest>
#include <QSignalSpy>

using KDrop::Platform::sanitizeNotificationText;
using KDrop::Platform::IncomingOfferActionRouter;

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

    void notificationActionsAreOneShotAndBoundToLiveOffers()
    {
        IncomingOfferActionRouter router;
        QSignalSpy accepted(&router, &IncomingOfferActionRouter::acceptRequested);
        QSignalSpy declined(&router, &IncomingOfferActionRouter::declineRequested);
        QVERIFY(accepted.isValid());
        QVERIFY(declined.isValid());

        QVERIFY(router.registerOffer(QStringLiteral("offer-accept")));
        QVERIFY(router.registerOffer(QStringLiteral("offer-decline")));
        QVERIFY(router.dispatch(QStringLiteral("offer-accept"), true));
        QVERIFY(router.dispatch(QStringLiteral("offer-decline"), false));
        QVERIFY(!router.dispatch(QStringLiteral("offer-accept"), false));
        QVERIFY(!router.dispatch(QStringLiteral("stale-offer"), true));
        QCOMPARE(accepted.size(), 1);
        QCOMPARE(accepted.constFirst().constFirst().toString(), QStringLiteral("offer-accept"));
        QCOMPARE(declined.size(), 1);
        QCOMPARE(declined.constFirst().constFirst().toString(), QStringLiteral("offer-decline"));
    }

    void disabledOrDismissedOffersCannotBeAuthorizedFromNotifications()
    {
        IncomingOfferActionRouter router;
        QSignalSpy accepted(&router, &IncomingOfferActionRouter::acceptRequested);
        QSignalSpy declined(&router, &IncomingOfferActionRouter::declineRequested);
        QVERIFY(router.registerOffer(QStringLiteral("dismissed")));
        router.dismissOffer(QStringLiteral("dismissed"));
        QVERIFY(!router.dispatch(QStringLiteral("dismissed"), true));

        QVERIFY(router.registerOffer(QStringLiteral("disabled")));
        router.setEnabled(false);
        QVERIFY(!router.dispatch(QStringLiteral("disabled"), true));
        QVERIFY(!router.registerOffer(QStringLiteral("disabled-while-off")));
        QCOMPARE(accepted.size(), 0);
        QCOMPARE(declined.size(), 0);
    }
};

QTEST_GUILESS_MAIN(NotificationSanitizerTest)
#include "notifications_sanitizer_test.moc"
