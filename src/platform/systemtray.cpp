#include "systemtray.h"

#include <KStatusNotifierItem>
#include <QAction>
#include <QMenu>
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
    m_menu->addSeparator();
    auto *quit = m_menu->addAction(QIcon::fromTheme(u"application-exit"_s), tr("Quit"));
    m_item->setContextMenu(m_menu);

    connect(open, &QAction::triggered, this, &SystemTray::openRequested);
    connect(quit, &QAction::triggered, this, &SystemTray::quitRequested);
    connect(m_item, &KStatusNotifierItem::activateRequested, this,
            [this](bool, const QPoint &) { Q_EMIT openRequested(); });
}

SystemTray::~SystemTray() = default;

void SystemTray::setReceiving(bool receiving)
{
    m_item->setToolTip(u"kdrop"_s, tr("KDrop"), receiving ? tr("Visible to nearby Apple devices") : tr("AirDrop sharing is off"));
}

void SystemTray::setPendingOffer(bool pending)
{
    m_item->setStatus(pending ? KStatusNotifierItem::NeedsAttention : KStatusNotifierItem::Active);
}

} // namespace KDrop::Platform
