#include "notifications.h"

#include <KNotification>
#include <QStringList>

using namespace Qt::StringLiterals;

namespace KDrop::Platform {
namespace {
constexpr QLatin1StringView NotificationComponent("com.github.EmkaczLabs.KDrop");

KNotification *createNotification(const QString &eventId, KNotification::NotificationFlags flags, QObject *parent)
{
    auto *notification = new KNotification(eventId, flags, parent);
    notification->setComponentName(NotificationComponent);
    notification->setAutoDelete(true);
    return notification;
}

bool isBidiControl(ushort value)
{
    return value == 0x061c || value == 0x200e || value == 0x200f
        || (value >= 0x202a && value <= 0x202e)
        || (value >= 0x2066 && value <= 0x206f);
}

bool isUnsafeControl(ushort value)
{
    return value <= 0x001f || (value >= 0x007f && value <= 0x009f)
        || value == 0x2028 || value == 0x2029;
}
}

QString sanitizeNotificationText(const QString &text, qsizetype maxLength)
{
    if (maxLength <= 0)
        return {};

    constexpr QChar replacement = QChar(0xfffd);
    constexpr QChar ellipsis = QChar(0x2026);
    const qsizetype contentLimit = maxLength - 1;
    QString clean;
    clean.reserve(qMin(text.size(), maxLength));

    qsizetype i = 0;
    bool truncated = false;
    while (i < text.size()) {
        const QChar current = text.at(i);
        QStringView piece(&current, 1);
        qsizetype consumed = 1;

        if (current.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
            piece = QStringView(text.constData() + i, 2);
            consumed = 2;
        } else if (current.isSurrogate()) {
            piece = QStringView(&replacement, 1);
        } else if (isUnsafeControl(current.unicode())) {
            // Treat CRLF as one delimiter so a hostile filename cannot split
            // or visually impersonate separate notification entries.
            if (current == u'\r' && i + 1 < text.size() && text.at(i + 1) == u'\n')
                consumed = 2;
            piece = QStringView(u" ", 1);
        } else if (isBidiControl(current.unicode())) {
            piece = QStringView(&replacement, 1);
        }

        if (clean.size() + piece.size() > contentLimit) {
            truncated = true;
            break;
        }
        clean.append(piece);
        i += consumed;
    }

    truncated = truncated || i < text.size();
    if (truncated) {
        clean.append(ellipsis);
    }
    return clean;
}

IncomingOfferActionRouter::IncomingOfferActionRouter(QObject *parent)
    : QObject(parent)
{
}

void IncomingOfferActionRouter::setEnabled(bool enabled)
{
    m_enabled = enabled;
    if (!m_enabled)
        m_pendingOffers.clear();
}

bool IncomingOfferActionRouter::registerOffer(const QString &requestId)
{
    if (!m_enabled || requestId.isEmpty() || requestId.size() > 128
        || m_pendingOffers.size() >= 128 || m_pendingOffers.contains(requestId))
        return false;
    m_pendingOffers.insert(requestId);
    return true;
}

void IncomingOfferActionRouter::dismissOffer(const QString &requestId)
{
    m_pendingOffers.remove(requestId);
}

bool IncomingOfferActionRouter::dispatch(const QString &requestId, bool accept)
{
    if (!m_enabled || !m_pendingOffers.remove(requestId))
        return false;
    if (accept)
        Q_EMIT acceptRequested(requestId);
    else
        Q_EMIT declineRequested(requestId);
    return true;
}

Notifications::Notifications(QObject *parent)
    : QObject(parent)
{
    connect(&m_offerActionRouter, &IncomingOfferActionRouter::acceptRequested,
            this, &Notifications::acceptRequested);
    connect(&m_offerActionRouter, &IncomingOfferActionRouter::declineRequested,
            this, &Notifications::declineRequested);
}

void Notifications::setEnabled(bool enabled)
{
    m_enabled = enabled;
    m_offerActionRouter.setEnabled(enabled);
    if (!enabled) {
        const auto ids = m_offers.keys();
        for (const QString &id : ids)
            dismissIncomingOffer(id);
    }
}

void Notifications::showIncomingOffer(const IncomingOffer &offer)
{
    if (!m_enabled || offer.requestId.isEmpty() || offer.requestId.size() > 128)
        return;
    if (!m_offerActionRouter.registerOffer(offer.requestId))
        return;
    // Let Plasma expire the popup if the offer ends before KF6 gets its D-Bus
    // notification ID. The application still tracks the offer until the backend ends it.
    auto *notification = createNotification(u"incomingTransfer"_s, KNotification::CloseOnTimeout, this);
    notification->setTitle(sanitizeNotificationText(
        tr("Incoming AirDrop offer from %1").arg(sanitizeNotificationText(offer.senderName, 180)), 256));

    QStringList details;
    if (offer.fileNames.isEmpty()) {
        // URL metadata is intentionally not exposed or opened from a notification.
        details.append(tr("Shared link"));
    } else {
        const qsizetype count = qMin(offer.fileNames.size(), 8);
        for (qsizetype i = 0; i < count; ++i) {
            const QString size = i < offer.fileSizes.size()
                ? sanitizeNotificationText(offer.fileSizes.at(i), 64) : QString{};
            const QString sanitizedName = sanitizeNotificationText(offer.fileNames.at(i), 180);
            const QString name = sanitizedName.isEmpty() ? tr("File name unavailable") : sanitizedName;
            details.append(size.isEmpty() ? name : tr("%1 (%2)").arg(name, size));
        }
        if (offer.fileNames.size() > count)
            details.append(tr("and %1 more files").arg(offer.fileNames.size() - count));
    }
    notification->setText(sanitizeNotificationText(details.join(u" · "_s), 2048).toHtmlEscaped());
    notification->setIconName(u"kdrop"_s);
    notification->setUrgency(KNotification::NormalUrgency);

    auto *accept = notification->addAction(tr("Accept"));
    auto *decline = notification->addAction(tr("Decline"));
    const QString id = offer.requestId;
    const QPointer<KNotification> trackedNotification(notification);
    const auto dispatch = [this, id, trackedNotification](bool accepted) {
        if (m_offers.value(id) != trackedNotification || !m_offerActionRouter.dispatch(id, accepted))
            return;
        if (m_offers.value(id) == trackedNotification)
            dismissIncomingOffer(id);
    };
    connect(accept, &KNotificationAction::activated, this, [dispatch] { dispatch(true); });
    connect(decline, &KNotificationAction::activated, this, [dispatch] { dispatch(false); });
    m_offers.insert(id, notification);
    connect(notification, &KNotification::closed, this, [this, id, trackedNotification] {
        if (m_offers.value(id) == trackedNotification) {
            m_offers.remove(id);
            m_offerActionRouter.dismissOffer(id);
        }
    });
    notification->sendEvent();
}

void Notifications::dismissIncomingOffer(const QString &requestId)
{
    m_offerActionRouter.dismissOffer(requestId);
    const auto notification = m_offers.take(requestId);
    if (notification)
        notification->close();
}

void Notifications::showTransferComplete(const QStringList &displayNames, const QStringList &receivedPaths,
                                         const QString &destination)
{
    if (!m_enabled)
        return;
    auto *notification = createNotification(u"transferComplete"_s, KNotification::CloseOnTimeout, this);
    notification->setTitle(tr("AirDrop transfer complete"));
    QStringList visibleNames;
    for (qsizetype i = 0; i < qMin(displayNames.size(), 8); ++i)
        visibleNames.append(sanitizeNotificationText(displayNames.at(i), 180));
    if (displayNames.size() > visibleNames.size())
        visibleNames.append(tr("and %1 more files").arg(displayNames.size() - visibleNames.size()));
    notification->setText(sanitizeNotificationText(visibleNames.join(u" · "_s), 2048).toHtmlEscaped());
    notification->setIconName(u"kdrop"_s);
    if (!receivedPaths.isEmpty()) {
        auto *open = notification->addAction(receivedPaths.size() > 1 ? tr("Open files") : tr("Open file"));
        auto *openFolder = notification->addAction(tr("Open containing folder"));
        connect(open, &KNotificationAction::activated, this, [this, receivedPaths] {
            Q_EMIT openReceivedFileRequested(receivedPaths);
        });
        connect(openFolder, &KNotificationAction::activated, this, [this, destination] {
            Q_EMIT openDestinationRequested(destination);
        });
    }
    notification->sendEvent();
}

void Notifications::showTransferFailure(const QString &message)
{
    if (!m_enabled)
        return;
    auto *notification = createNotification(u"transferFailed"_s, KNotification::CloseOnTimeout, this);
    notification->setTitle(tr("AirDrop transfer failed"));
    notification->setText(sanitizeNotificationText(message, 1024).toHtmlEscaped());
    notification->setIconName(u"dialog-error"_s);
    notification->sendEvent();
}

} // namespace KDrop::Platform
