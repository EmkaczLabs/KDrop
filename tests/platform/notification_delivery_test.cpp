#include "../../src/platform/desktopintegration.h"

#include <KStatusNotifierItem>
#include <QAction>
#include <QFileInfo>
#include <QMenu>

#include <QDBusConnection>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;
using KDrop::Platform::Notifications;

class NotificationService final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    struct Popup {
        uint id;
        QString app;
        QString body;
        QStringList actions;
        QVariantMap hints;
        int timeout;
    };

    QList<Popup> popups;
    QList<uint> closed;

public Q_SLOTS:
    QStringList GetCapabilities() const
    {
        return {u"actions"_s, u"body"_s, u"body-markup"_s};
    }

    uint Notify(const QString &app, uint, const QString &, const QString &, const QString &body,
                const QStringList &actions, const QVariantMap &hints, int timeout)
    {
        const uint id = uint(popups.size()) + 1;
        popups.append({id, app, body, actions, hints, timeout});
        return id;
    }

    void CloseNotification(uint id)
    {
        closed.append(id);
        Q_EMIT NotificationClosed(id, 3);
    }

Q_SIGNALS:
    void ActionInvoked(uint id, const QString &action);
    void NotificationClosed(uint id, uint reason);
};

class NotificationDeliveryTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QGuiApplication::setDesktopFileName(u"com.github.EmkaczLabs.KDrop"_s);
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.registerObject(u"/org/freedesktop/Notifications"_s, &m_service,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QVERIFY(bus.registerService(u"org.freedesktop.Notifications"_s));
    }

    void sendsNativeEventsAndRoutesExplicitActions()
    {
        Notifications notifications;
        QSignalSpy accepted(&notifications, &Notifications::acceptRequested);
        QSignalSpy declined(&notifications, &Notifications::declineRequested);
        QSignalSpy openFiles(&notifications, &Notifications::openReceivedFileRequested);

        const auto acceptOffer = KDrop::Platform::IncomingOffer{u"accept-request"_s, u"Phone"_s, {u"<b>photo</b>"_s}, {}};
        notifications.showIncomingOffer(acceptOffer);
        notifications.showIncomingOffer(acceptOffer);
        QTRY_COMPARE(m_service.popups.size(), 1);
        const auto incoming = m_service.popups.at(0);
        QCOMPARE(incoming.app, u"KDrop"_s);
        QCOMPARE(incoming.hints.value(u"desktop-entry"_s).toString(), u"com.github.EmkaczLabs.KDrop"_s);
        QCOMPARE(incoming.hints.value(u"x-kde-appname"_s).toString(), u"com.github.EmkaczLabs.KDrop"_s);
        QCOMPARE(incoming.hints.value(u"x-kde-eventId"_s).toString(), u"incomingTransfer"_s);
        QCOMPARE(incoming.body, u"&lt;b&gt;photo&lt;/b&gt;"_s);
        QCOMPARE(incoming.timeout, -1);
        QCOMPARE(incoming.actions.size(), 4);
        QCOMPARE(incoming.actions.at(1), u"Accept"_s);
        QCOMPARE(incoming.actions.at(3), u"Decline"_s);
        QCOMPARE(accepted.size(), 0);
        QCOMPARE(declined.size(), 0);

        Q_EMIT m_service.ActionInvoked(incoming.id, incoming.actions.at(0));
        QTRY_COMPARE(accepted.size(), 1);
        QCOMPARE(accepted.at(0).at(0).toString(), acceptOffer.requestId);
        QTRY_VERIFY(m_service.closed.contains(incoming.id));
        Q_EMIT m_service.ActionInvoked(incoming.id, incoming.actions.at(2));

        const auto declineOffer = KDrop::Platform::IncomingOffer{u"decline-request"_s, u"Phone"_s, {u"photo"_s}, {}};
        notifications.showIncomingOffer(declineOffer);
        QTRY_COMPARE(m_service.popups.size(), 2);
        const auto second = m_service.popups.at(1);
        Q_EMIT m_service.ActionInvoked(second.id, second.actions.at(2));
        QTRY_COMPARE(declined.size(), 1);
        QCOMPARE(declined.at(0).at(0).toString(), declineOffer.requestId);
        QTRY_VERIFY(m_service.closed.contains(second.id));

        notifications.showTransferComplete({u"photo"_s}, {u"/received/photo"_s}, u"/received"_s);
        QTRY_COMPARE(m_service.popups.size(), 3);
        const auto complete = m_service.popups.at(2);
        QCOMPARE(complete.hints.value(u"x-kde-eventId"_s).toString(), u"transferComplete"_s);
        QCOMPARE(complete.actions.size(), 4);
        Q_EMIT m_service.ActionInvoked(complete.id, complete.actions.at(0));
        QTRY_COMPARE(openFiles.size(), 1);
        QCOMPARE(openFiles.at(0).at(0).toStringList(), QStringList{u"/received/photo"_s});

        notifications.showTransferComplete({}, {}, {});
        QTRY_COMPARE(m_service.popups.size(), 4);
        const auto noLocalFiles = m_service.popups.at(3);
        QCOMPARE(noLocalFiles.hints.value(u"x-kde-eventId"_s).toString(), u"transferComplete"_s);
        QVERIFY(noLocalFiles.actions.isEmpty());

        notifications.showTransferFailure(u"Read error"_s);
        QTRY_COMPARE(m_service.popups.size(), 5);
        QCOMPARE(m_service.popups.at(4).hints.value(u"x-kde-eventId"_s).toString(), u"transferFailed"_s);

        notifications.showIncomingOffer({u"disable-request"_s, u"Phone"_s, {u"photo"_s}, {}});
        QTRY_COMPARE(m_service.popups.size(), 6);
        const auto disabled = m_service.popups.at(5);
        notifications.setEnabled(false);
        Q_EMIT m_service.ActionInvoked(disabled.id, disabled.actions.at(0));
        notifications.showIncomingOffer(acceptOffer);
        QTest::qWait(50);
        QCOMPARE(m_service.popups.size(), 6);
        QCOMPARE(accepted.size(), 1);
        QCOMPARE(declined.size(), 1);
    }

    void retriesTrayCleanupAndDismissesOffersOnHelperExit()
    {
        const QString helper = QCoreApplication::applicationDirPath() + u"/kdrop-backend"_s;
        QVERIFY(QFileInfo(helper).isExecutable());
        const qsizetype initialPopups = m_service.popups.size();
        OwlyController controller;
        KDrop::Platform::SystemTray tray(nullptr);
        Notifications notifications;
        int presentations = 0;
        DesktopIntegration desktop(controller, tray, notifications, [&] { ++presentations; });
        QSignalSpy accepted(&notifications, &Notifications::acceptRequested);
        QSignalSpy declined(&notifications, &Notifications::declineRequested);
        auto *item = tray.findChild<KStatusNotifierItem *>();
        QVERIFY(item && item->contextMenu());
        controller.probe();
        QTRY_COMPARE(m_service.popups.size(), initialPopups + 2);
        QVERIFY(!controller.radioActive());
        QVERIFY(controller.radioLeaseOwned());
        QCOMPARE(item->status(), KStatusNotifierItem::NeedsAttention);

        QAction *retry = nullptr;
        for (auto *action : item->contextMenu()->actions()) {
            if (action->text() == u"Retry radio cleanup"_s)
                retry = action;
        }
        QVERIFY(retry);
        QVERIFY(retry->isChecked());
        const auto first = m_service.popups.at(initialPopups);
        const auto second = m_service.popups.at(initialPopups + 1);
        // Only a stop command makes the fixture exit. No withdrawal or response
        // is sent for either offer, just as when the helper loses its connection.
        retry->trigger();
        QTRY_VERIFY(!controller.backendReady());
        QCOMPARE(presentations, 0);
        QVERIFY(!controller.radioLeaseOwned());
        QCOMPARE(retry->text(), u"Enable AirDrop"_s);
        QCOMPARE(item->status(), KStatusNotifierItem::Active);
        QTRY_VERIFY(m_service.closed.contains(first.id));
        QTRY_VERIFY(m_service.closed.contains(second.id));
        Q_EMIT m_service.ActionInvoked(first.id, first.actions.at(0));
        Q_EMIT m_service.ActionInvoked(second.id, second.actions.at(2));
        QTest::qWait(50);
        QCOMPARE(accepted.size(), 0);
        QCOMPARE(declined.size(), 0);
    }

private:
    NotificationService m_service;
};

QTEST_MAIN(NotificationDeliveryTest)
#include "notification_delivery_test.moc"
