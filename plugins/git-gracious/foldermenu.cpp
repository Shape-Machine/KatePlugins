// SPDX-License-Identifier: GPL-2.0-or-later

#include "foldermenu.h"
#include "gitstatus.h"

#include <KBookmark>
#include <KBookmarkManager>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPointer>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include <utility>

namespace GitGracious
{
namespace
{
constexpr int recentLimit = 10;
constexpr int folderRole = Qt::UserRole;

struct Bookmark {
    QString title;
    QString folder;
    QList<Bookmark> children;
};

KConfigGroup historyConfig()
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kateplugins_git_graciousrc"), KConfig::SimpleConfig);
    return KConfigGroup(config, QStringLiteral("History"));
}

QStringList recentFolders()
{
    return historyConfig().readEntry("RecentFolders", QStringList()).mid(0, recentLimit);
}

QList<Bookmark> readBookmarks(const KBookmarkGroup &group)
{
    QList<Bookmark> result;
    for (auto bookmark = group.first(); !bookmark.isNull(); bookmark = group.next(bookmark)) {
        if (bookmark.isGroup()) {
            result.append(Bookmark{bookmark.text(), {}, readBookmarks(bookmark.toGroup())});
        } else if (!bookmark.isSeparator() && bookmark.url().isLocalFile()) {
            result.append(Bookmark{bookmark.text(), bookmark.url().toLocalFile(), {}});
        }
    }
    return result;
}

QList<Bookmark> filesystemBookmarks()
{
    const QString file = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("kate/fsbookmarks.xml"));
    if (file.isEmpty()) {
        return {};
    }
    KBookmarkManager manager(file);
    return readBookmarks(manager.root());
}

QList<Bookmark> repositoryBookmarks(QList<Bookmark> bookmarks)
{
    QList<Bookmark> result;
    for (auto &bookmark : bookmarks) {
        if (bookmark.folder.isEmpty()) {
            bookmark.children = repositoryBookmarks(std::move(bookmark.children));
            if (!bookmark.children.isEmpty()) {
                result.append(std::move(bookmark));
            }
        } else {
            bookmark.folder = QFileInfo(bookmark.folder).canonicalFilePath();
            if (!bookmark.folder.isEmpty() && isGitWorktree(bookmark.folder)) {
                result.append(std::move(bookmark));
            }
        }
    }
    return result;
}

QString bookmarkTitle(const Bookmark &bookmark)
{
    return bookmark.title.isEmpty() ? QDir::toNativeSeparators(bookmark.folder) : bookmark.title;
}

QString menuLabel(QString text)
{
    return text.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

void addFolderAction(QMenu &menu, QAction *before, const QString &title, const QString &folder,
                     const std::function<void(const QString &)> &openFolder)
{
    auto *action = new QAction(menuLabel(title), &menu);
    action->setToolTip(QDir::toNativeSeparators(folder));
    QObject::connect(action, &QAction::triggered, &menu, [openFolder, folder] { openFolder(folder); });
    menu.insertAction(before, action);
}

void addBookmarks(QMenu &menu, QAction *before, const QList<Bookmark> &bookmarks,
                  const std::function<void(const QString &)> &openFolder)
{
    for (const auto &bookmark : bookmarks) {
        if (bookmark.folder.isEmpty()) {
            auto *submenu = new QMenu(menuLabel(bookmark.title), &menu);
            submenu->setToolTipsVisible(true);
            addBookmarks(*submenu, nullptr, bookmark.children, openFolder);
            menu.insertMenu(before, submenu);
        } else {
            addFolderAction(menu, before, bookmarkTitle(bookmark), bookmark.folder, openFolder);
        }
    }
}
QTreeWidgetItem *addFolderItem(QTreeWidgetItem *parent, const QString &title, const QString &folder)
{
    auto *item = new QTreeWidgetItem(parent, {title});
    if (folder.isEmpty()) {
        item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
    } else {
        item->setData(0, folderRole, folder);
        item->setToolTip(0, QDir::toNativeSeparators(folder));
    }
    return item;
}

void addBookmarkItems(QTreeWidgetItem *parent, const QList<Bookmark> &bookmarks)
{
    for (const auto &bookmark : bookmarks) {
        auto *item = addFolderItem(parent, bookmarkTitle(bookmark), bookmark.folder);
        if (!bookmark.children.isEmpty()) {
            addBookmarkItems(item, bookmark.children);
            item->setExpanded(true);
        }
    }
}
}

FolderMenu::FolderMenu(QWidget *parent, QAction *browse, std::function<void(const QString &)> openFolder)
    : QMenu(parent)
{
    setToolTipsVisible(true);
    connect(this, &QMenu::aboutToShow, this, [this, browse, openFolder] {
        qDeleteAll(findChildren<QMenu *>(QString(), Qt::FindDirectChildrenOnly));
        clear();

        QAction *checking = nullptr;
        auto bookmarks = filesystemBookmarks();
        if (!bookmarks.isEmpty()) {
            auto *bookmarkSection = addSection(i18n("Filesystem Bookmarks"));
            checking = addAction(i18n("Checking bookmarks…"));
            checking->setEnabled(false);

            auto *watcher = new QFutureWatcher<QList<Bookmark>>(this);
            connect(watcher, &QFutureWatcherBase::finished, this,
                    [this, watcher, section = QPointer(bookmarkSection), placeholder = QPointer(checking), openFolder] {
                watcher->deleteLater();
                if (!placeholder) {
                    return;
                }
                const auto repositories = watcher->result();
                if (repositories.isEmpty()) {
                    delete section.data();
                } else {
                    addBookmarks(*this, placeholder, repositories, openFolder);
                }
                delete placeholder.data();
            });
            watcher->setFuture(QtConcurrent::run(repositoryBookmarks, std::move(bookmarks)));
        }

        const auto recent = recentFolders();
        if (!recent.isEmpty()) {
            addSection(i18n("Recent Repository Folders"));
            for (const auto &folder : recent) {
                addFolderAction(*this, nullptr, QDir::toNativeSeparators(folder), folder, openFolder);
            }
        }
        if (checking || !recent.isEmpty()) {
            addSeparator();
        }
        addAction(browse->icon(), browse->text(), browse, &QAction::trigger);
    });
}

void FolderMenu::remember(const QString &folder)
{
    auto history = historyConfig();
    auto recent = history.readEntry("RecentFolders", QStringList());
    recent.removeAll(folder);
    recent.prepend(folder);
    history.writeEntry("RecentFolders", recent.mid(0, recentLimit));
}

FolderList::FolderList(QWidget *parent, std::function<void(const QString &)> openFolder)
    : QTreeWidget(parent)
    , m_bookmarks(new QTreeWidgetItem(this, {i18n("Filesystem Bookmarks")}))
    , m_recent(new QTreeWidgetItem(this, {i18n("Recent Repository Folders")}))
{
    setAccessibleName(i18n("Repository folders"));
    setHeaderHidden(true);
    setUniformRowHeights(true);
    setAlternatingRowColors(true);
    for (auto *section : {m_bookmarks, m_recent}) {
        section->setFlags(section->flags() & ~Qt::ItemIsSelectable);
        auto font = section->font(0);
        font.setBold(true);
        section->setFont(0, font);
        section->setHidden(true);
    }

    const auto activate = [openFolder = std::move(openFolder)](QTreeWidgetItem *item) {
        const QString folder = item->data(0, folderRole).toString();
        if (!folder.isEmpty()) {
            openFolder(folder);
        }
    };
    connect(this, &QTreeWidget::itemDoubleClicked, this, activate);
    auto *open = new QAction(this);
    open->setShortcuts({QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)});
    open->setShortcutContext(Qt::WidgetShortcut);
    addAction(open);
    connect(open, &QAction::triggered, this, [this, activate] {
        if (auto *item = currentItem()) {
            activate(item);
        }
    });
}

void FolderList::refresh()
{
    qDeleteAll(m_recent->takeChildren());
    for (const auto &folder : recentFolders()) {
        addFolderItem(m_recent, QDir::toNativeSeparators(folder), folder);
    }
    m_recent->setHidden(m_recent->childCount() == 0);
    m_recent->setExpanded(true);

    if (m_checkingBookmarks) {
        return;
    }
    auto bookmarks = filesystemBookmarks();
    qDeleteAll(m_bookmarks->takeChildren());
    m_bookmarks->setHidden(bookmarks.isEmpty());
    if (bookmarks.isEmpty()) {
        return;
    }
    addFolderItem(m_bookmarks, i18n("Checking bookmarks…"), {});
    m_bookmarks->setExpanded(true);

    auto *watcher = new QFutureWatcher<QList<Bookmark>>(this);
    m_checkingBookmarks = true;
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        m_checkingBookmarks = false;
        qDeleteAll(m_bookmarks->takeChildren());
        addBookmarkItems(m_bookmarks, watcher->result());
        m_bookmarks->setHidden(m_bookmarks->childCount() == 0);
        m_bookmarks->setExpanded(true);
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run(repositoryBookmarks, std::move(bookmarks)));
}
}
