#include "systemtray.h"
#include "notifications.h"

#include <KStatusNotifierItem>
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QIcon>
#include <QSignalBlocker>
#include <QSystemTrayIcon>
#include <utility>
#include <QWindow>

using namespace Qt::StringLiterals;

namespace KDrop::Platform {

SystemTray::SystemTray(QWindow *window, QObject *parent)
    : QObject(parent)
    , m_item(new KStatusNotifierItem(u"com.github.EmkaczLabs.KDrop"_s, this))
    , m_menu(new QMenu)
{
    m_item->setCategory(KStatusNotifierItem::ApplicationStatus);
    m_item->setTitle(tr("KDrop"));
    m_item->setIconByName(u"kdrop"_s);
    m_item->setToolTip(u"kdrop"_s, tr("KDrop"), tr("AirDrop sharing is off"));
    m_item->setStatus(KStatusNotifierItem::Active);
    m_item->setAssociatedWindow(window);

    auto *open = m_menu->addAction(QIcon::fromTheme(u"document-open"_s), tr("Open KDrop"));
    m_radioAction = m_menu->addAction(tr("Enable AirDrop"));
    m_radioAction->setCheckable(true);
    connect(m_radioAction, &QAction::triggered, this, &SystemTray::toggleRadioRequested);

    auto *visibilityMenu = m_menu->addMenu(tr("Visibility duration"));
    auto *visibilityGroup = new QActionGroup(visibilityMenu);
    visibilityGroup->setExclusive(true);
    const QList<QPair<QString, int>> durations = {
        {tr("10 minutes"), 600}, {tr("30 minutes"), 1800}, {tr("Until disabled"), 0}
    };
    for (const auto &[label, seconds] : durations) {
        auto *action = visibilityMenu->addAction(label);
        action->setCheckable(true);
        action->setData(seconds);
        visibilityGroup->addAction(action);
        m_visibilityActions.append(action);
        connect(action, &QAction::triggered, this, [this, seconds] {
            Q_EMIT visibilityDurationRequested(seconds);
        });
    }
    m_menu->addSeparator();
    auto *send = m_menu->addAction(QIcon::fromTheme(u"document-send"_s), tr("Send files…"));
    auto *folder = m_menu->addAction(QIcon::fromTheme(u"folder-open"_s), tr("Open receive folder"));
    auto *settings = m_menu->addAction(QIcon::fromTheme(u"configure"_s), tr("Settings"));
    m_menu->addSeparator();
    auto *quit = m_menu->addAction(QIcon::fromTheme(u"application-exit"_s), tr("Quit"));
    m_item->setContextMenu(m_menu);

    connect(open, &QAction::triggered, this, &SystemTray::openRequested);
    connect(send, &QAction::triggered, this, &SystemTray::sendFilesRequested);
    connect(folder, &QAction::triggered, this, &SystemTray::openReceiveFolderRequested);
    connect(settings, &QAction::triggered, this, &SystemTray::settingsRequested);
    connect(quit, &QAction::triggered, this, &SystemTray::quitRequested);
    connect(m_item, &KStatusNotifierItem::activateRequested, this,
            [this](bool, const QPoint &) { Q_EMIT openRequested(); });
}

SystemTray::~SystemTray()
{
    delete m_menu;
}

void SystemTray::setReceiving(bool receiving)
{
    m_receiving = receiving;
    if (m_radioAction) {
        const QSignalBlocker blocker(m_radioAction);
        m_radioAction->setChecked(receiving);
        m_radioAction->setText(receiving ? (m_mockMode ? tr("Stop mock session") : tr("Disable AirDrop"))
                                        : (m_mockMode ? tr("Start mock session") : tr("Enable AirDrop")));
    }
    refreshStatus();
}

void SystemTray::setPendingOffer(bool pending)
{
    m_pendingOffer = pending;
    refreshStatus();
}

void SystemTray::setRadioActive(bool active)
{
    setReceiving(active);
}

void SystemTray::setMockMode(bool mockMode)
{
    m_mockMode = mockMode;
    setReceiving(m_receiving);
}

void SystemTray::setVisibilityDuration(int seconds)
{
    for (QAction *action : std::as_const(m_visibilityActions)) {
        const QSignalBlocker blocker(action);
        action->setChecked(action->data().toInt() == seconds);
    }
}

bool SystemTray::available() const
{
    // KStatusNotifierItem has no host-registration query; use Qt's platform
    // tray availability check conservatively before allowing hide-to-tray.
    return m_item && QSystemTrayIcon::isSystemTrayAvailable();
}

void SystemTray::setSending(bool sending)
{
    m_sending = sending;
    refreshStatus();
}

void SystemTray::setStarting(bool starting)
{
    m_starting = starting;
    refreshStatus();
}

void SystemTray::setDiscovering(bool discovering)
{
    m_discovering = discovering;
    refreshStatus();
}

void SystemTray::setError(const QString &message)
{
    m_error = message;
    refreshStatus();
}

void SystemTray::refreshStatus()
{
    const QString state = !m_error.isEmpty() ? m_error
        : m_starting ? tr("Starting AirDrop")
        : m_discovering ? tr("Searching for devices")
        : m_sending ? tr("Sending files")
        : m_receiving ? (m_mockMode ? tr("Mock sharing session active") : tr("Visible to nearby Apple devices"))
        : tr("AirDrop sharing is off");
    const QString icon = !m_error.isEmpty() ? u"dialog-error"_s
        : (m_starting || m_discovering) ? u"view-refresh"_s
        : m_sending ? u"document-send"_s
        : m_receiving ? u"network-wireless"_s
        : u"kdrop"_s;
    m_item->setIconByName(icon);
    m_item->setToolTip(u"kdrop"_s, tr("KDrop"), sanitizeNotificationText(state, 512));
    m_item->setStatus(m_pendingOffer ? KStatusNotifierItem::NeedsAttention : KStatusNotifierItem::Active);
}

} // namespace KDrop::Platform
