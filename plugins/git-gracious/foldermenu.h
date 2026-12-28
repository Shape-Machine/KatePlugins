// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QMenu>

#include <functional>

namespace GitGracious
{
class FolderMenu final : public QMenu
{
public:
    FolderMenu(QWidget *parent, QAction *browse, std::function<void(const QString &)> openFolder);

    static void remember(const QString &folder);
};
}
