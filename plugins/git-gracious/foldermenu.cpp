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
            const QString title = bookmark.title.isEmpty() ? QDir::toNativeSeparators(bookmark.folder) : bookmark.title;
            addFolderAction(menu, before, title, bookmark.folder, openFolder);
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
        const QString file = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("kate/fsbookmarks.xml"));
        if (!file.isEmpty()) {
            KBookmarkManager manager(file);
            const auto bookmarks = readBookmarks(manager.root());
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
                watcher->setFuture(QtConcurrent::run(repositoryBookmarks, bookmarks));
            }
        }

        const auto recent = historyConfig().readEntry("RecentFolders", QStringList()).mid(0, recentLimit);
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
}
