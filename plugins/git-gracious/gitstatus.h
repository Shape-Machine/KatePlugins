// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QList>
#include <QStringList>

namespace GitGracious
{
enum class Group { Repository, Staged, Unstaged, Untracked, Conflicts };

struct FileChange {
    Group group;
    char code;
    QByteArray path;
    QByteArray originalPath;
};

struct Repository {
    QString root;
    QByteArray status;
    QString error;

    bool operator==(const Repository &other) const;
};

struct Snapshot {
    QList<Repository> repositories;
    QString error;
};

struct Status {
    QString branch;
    QList<FileChange> files;
};

QStringList gitArguments(const QStringList &arguments);
QString displayPath(const QByteArray &path);
bool isGitWorktree(const QString &folder);
Snapshot readSnapshot(const QString &folder, const QStringList &knownRoots, bool discover);
Status parseStatus(const QByteArray &output);
}
