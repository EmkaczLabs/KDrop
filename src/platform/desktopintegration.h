#pragma once

#include "../backend/owlycontroller.h"
#include "notifications.h"
#include "systemtray.h"

#include <QSet>
#include <functional>
#include <utility>

// Desktop actions are valid only for the backend session that created them.
class DesktopIntegration final : public QObject
{
public:
    DesktopIntegration(OwlyController &controller, KDrop::Platform::SystemTray &tray,
                       KDrop::Platform::Notifications &notifications, std::function<void()> presentWindow)
    {
        using namespace KDrop::Platform;
        const auto updateRadio = [&controller, &tray] {
            tray.setRadioState(controller.radioActive(), controller.radioLeaseOwned());
        };
        updateRadio();
        connect(&controller, &OwlyController::sessionDiagnosticsChanged, this, updateRadio);
        connect(&tray, &SystemTray::toggleRadioRequested, this,
                [&controller, present = std::move(presentWindow)] {
            if (controller.radioActive() || controller.radioLeaseOwned()) {
                controller.stopRadio();
            } else {
                present();
                controller.startRadio(controller.destination());
            }
        });

        connect(&controller, &OwlyController::incomingOffer, this,
                [this, &notifications, &controller, &tray](const QString &id, const QString &sender,
                                                         const QStringList &names, const QStringList &sizes) {
            if (id.isEmpty() || m_pending.contains(id) || m_pending.size() >= 128)
                return;
            m_pending.insert(id);
            tray.setPendingOffer(true);
            notifications.showIncomingOffer({id, controller.mockMode() ? QObject::tr("Mock device: %1").arg(sender) : sender,
                                             names, sizes});
        });
        connect(&notifications, &Notifications::acceptRequested, &controller, &OwlyController::acceptTransfer);
        connect(&notifications, &Notifications::declineRequested, &controller, &OwlyController::declineTransfer);
        connect(&controller, &OwlyController::backendEvent, this,
                [this, &notifications, &tray](const QVariantMap &event) {
            const QString name = event.value(QStringLiteral("event")).toString();
            if (name == QStringLiteral("transfer.withdrawn") || name == QStringLiteral("transfer.response")
                || name == QStringLiteral("transfer.completed") || name == QStringLiteral("transfer.failed")
                || name == QStringLiteral("transfer.declined_or_timed_out")
                || name == QStringLiteral("transfer.cancelled")) {
                const QString id = event.value(QStringLiteral("transfer_id")).toString();
                if (m_pending.remove(id)) {
                    notifications.dismissIncomingOffer(id);
                    tray.setPendingOffer(!m_pending.isEmpty());
                }
            }
        });
        connect(&controller, &OwlyController::backendReadyChanged, this, [this, &controller, &notifications, &tray] {
            if (controller.backendReady())
                return;
            for (const QString &id : std::as_const(m_pending))
                notifications.dismissIncomingOffer(id);
            m_pending.clear();
            tray.setPendingOffer(false);
        });
    }

private:
    QSet<QString> m_pending;
};
