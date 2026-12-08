#pragma once

#include <QObject>

class KStatusNotifierItem;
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

Q_SIGNALS:
    void openRequested();
    void quitRequested();

private:
    KStatusNotifierItem *m_item = nullptr;
    QMenu *m_menu = nullptr;
};

} // namespace KDrop::Platform
