#pragma once

#include <QObject>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QStringList>

class KNotification;

namespace KDrop::Platform {

struct IncomingOffer {
    QString requestId;
    QString senderName;
    QStringList fileNames;
    QStringList fileSizes;
};

/** Flattens notification-hostile controls/bidi formatting and bounds visible text.
 * maxLength is measured in UTF-16 code units, including a truncation ellipsis.
 */
QString sanitizeNotificationText(const QString &text, qsizetype maxLength = 1024);

/** Enforces one-shot, live-offer notification action routing independently of
 * KDE's notification-server action objects. */
class IncomingOfferActionRouter final : public QObject
{
    Q_OBJECT
public:
    explicit IncomingOfferActionRouter(QObject *parent = nullptr);
    void setEnabled(bool enabled);
    bool registerOffer(const QString &requestId);
    void dismissOffer(const QString &requestId);
    bool dispatch(const QString &requestId, bool accept);

Q_SIGNALS:
    void acceptRequested(const QString &requestId);
    void declineRequested(const QString &requestId);

private:
    QSet<QString> m_pendingOffers;
    bool m_enabled = true;
};

/** KDE notification presentation only. The backend remains responsible for
 * authorization and must bind requestId to a live, unexpired request.
 */
class Notifications final : public QObject
{
    Q_OBJECT
public:
    explicit Notifications(QObject *parent = nullptr);
    void setEnabled(bool enabled);
    void showIncomingOffer(const IncomingOffer &offer);
    void dismissIncomingOffer(const QString &requestId);
    void showTransferComplete(const QStringList &displayNames, const QStringList &receivedPaths,
                              const QString &destination);
    void showTransferFailure(const QString &message);

Q_SIGNALS:
    void acceptRequested(const QString &requestId);
    void declineRequested(const QString &requestId);
    void openReceivedFileRequested(const QStringList &fileNames);
    void openDestinationRequested(const QString &destination);

private:
    QHash<QString, QPointer<::KNotification>> m_offers;
    IncomingOfferActionRouter m_offerActionRouter;
    bool m_enabled = true;
};

} // namespace KDrop::Platform
