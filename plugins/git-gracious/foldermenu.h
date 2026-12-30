// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QMenu>
#include <QTreeWidget>

#include <functional>

namespace GitGracious
{
class FolderMenu final : public QMenu
{
public:
    FolderMenu(QWidget *parent, QAction *browse, std::function<void(const QString &)> openFolder);

    static void remember(const QString &folder);
};

class FolderList final : public QTreeWidget
{
public:
    FolderList(QWidget *parent, std::function<void(const QString &)> openFolder);

    void refresh();

private:
    QTreeWidgetItem *m_bookmarks;
    QTreeWidgetItem *m_recent;
    bool m_checkingBookmarks = false;
};
}
