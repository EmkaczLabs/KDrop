#pragma once

#include <QObject>
#include <QList>

class KStatusNotifierItem;
class QAction;
class QMenu;
class QWindow;

namespace KDrop::Platform {

/** Owns the system-tray item and translates menu/activation events into app intents.
 * It does not start or stop wireless hardware itself.
 */
class SystemTray final : public QObject
{
    Q_OBJECT
public:
    explicit SystemTray(QWindow *window, QObject *parent = nullptr);
    ~SystemTray() override;

    void setReceiving(bool receiving);
    void setPendingOffer(bool pending);
    void setRadioActive(bool active);
    void setMockMode(bool mockMode);
    void setVisibilityDuration(int seconds);
    void setSending(bool sending);
    void setStarting(bool starting);
    void setDiscovering(bool discovering);
    void setError(const QString &message);
    bool available() const;

Q_SIGNALS:
    void openRequested();
    void toggleRadioRequested();
    void visibilityDurationRequested(int seconds);
    void sendFilesRequested();
    void openReceiveFolderRequested();
    void settingsRequested();
    void quitRequested();

private:
    void refreshStatus();

    KStatusNotifierItem *m_item = nullptr;
    QMenu *m_menu = nullptr;
    QAction *m_radioAction = nullptr;
    QList<QAction *> m_visibilityActions;
    bool m_receiving = false;
    bool m_mockMode = false;
    bool m_sending = false;
    bool m_starting = false;
    bool m_discovering = false;
    QString m_error;
    bool m_pendingOffer = false;
};

} // namespace KDrop::Platform
