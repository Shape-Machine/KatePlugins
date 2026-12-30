// SPDX-License-Identifier: GPL-2.0-or-later

#include "gitstatus.h"

#include <KLocalizedString>

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>

namespace GitGracious
{
namespace
{
struct Result {
    QByteArray output;
    QString error;
};

Result readGit(const QString &git, const QString &dir, const QStringList &arguments)
{
    QProcess process;
    process.setWorkingDirectory(dir);
    process.start(git, gitArguments(arguments), QIODevice::ReadOnly);
    if (!process.waitForStarted()) {
        return {{}, process.errorString()};
    }
    if (!process.waitForFinished(15000)) {
        const QString error = process.errorString();
        process.kill();
        process.waitForFinished();
        return {{}, error};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const QString error = QString::fromUtf8(process.readAllStandardError()).trimmed();
        return {{}, error.isEmpty() ? i18n("Git exited with code %1.", process.exitCode()) : error};
    }
    return {process.readAllStandardOutput(), {}};
}

bool hasGitMarker(const QString &folder)
{
    const QFileInfo marker(QDir(folder).filePath(QStringLiteral(".git")));
    return marker.isFile() || marker.isDir();
}

Result readWorktreeRoot(const QString &git, const QString &folder)
{
    return readGit(git, folder, {QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel")});
}

QStringList discoverRoots(const QString &folder)
{
    QSet<QString> roots;
    QStringList pending{folder};
    while (!pending.isEmpty()) {
        const QString directory = pending.takeLast();
        const QDir dir(directory);
        if (hasGitMarker(directory)) {
            roots.insert(directory);
        }

        QDirIterator entries(directory, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        while (entries.hasNext()) {
            entries.next();
            if (entries.fileName() != QLatin1String(".git")) {
                pending.append(entries.filePath());
            }
        }
    }

    auto ordered = roots.values();
    ordered.sort();
    return ordered;
}

bool isConflict(char index, char worktree)
{
    return index == 'U' || worktree == 'U' || (index == 'A' && worktree == 'A') || (index == 'D' && worktree == 'D');
}
}

bool Repository::operator==(const Repository &other) const
{
    return root == other.root && status == other.status && error == other.error;
}

QStringList gitArguments(const QStringList &arguments)
{
    return QStringList{QStringLiteral("--no-pager"), QStringLiteral("--literal-pathspecs")} + arguments;
}

QString displayPath(const QByteArray &path)
{
    QString name = QString::fromUtf8(path);
    name.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    name.replace(QLatin1Char('\r'), QStringLiteral("\\r"));
    name.replace(QLatin1Char('\t'), QStringLiteral("\\t"));
    return name;
}

bool isGitWorktree(const QString &folder)
{
    if (!hasGitMarker(folder)) {
        return false;
    }
    const QString git = QStandardPaths::findExecutable(QStringLiteral("git"));
    return !git.isEmpty() && readWorktreeRoot(git, folder).output.chopped(1) == folder.toUtf8();
}

Snapshot readSnapshot(const QString &folder, const QStringList &knownRoots, bool discover)
{
    const QString git = QStandardPaths::findExecutable(QStringLiteral("git"));
    if (git.isEmpty()) {
        return {{}, i18n("Git was not found on PATH.")};
    }

    Snapshot snapshot;
    const auto roots = discover ? discoverRoots(folder) : knownRoots;
    for (const QString &root : roots) {
        const auto topLevel = readWorktreeRoot(git, root);
        if (!topLevel.error.isEmpty()) {
            snapshot.repositories.append({root, {}, topLevel.error});
            continue;
        }
        // A missing or malformed .git marker can make Git resolve to an enclosing worktree.
        if (topLevel.output.chopped(1) != root.toUtf8()) {
            continue;
        }
        const auto result = readGit(git,
                                    root,
                                    {QStringLiteral("--no-optional-locks"),
                                     QStringLiteral("status"),
                                     QStringLiteral("--porcelain=v1"),
                                     QStringLiteral("-z"),
                                     QStringLiteral("--branch"),
                                     QStringLiteral("--untracked-files=all")});
        snapshot.repositories.append({root, result.output, result.error});
    }
    return snapshot;
}

Status parseStatus(const QByteArray &output)
{
    Status status;
    const auto records = output.split('\0');
    for (qsizetype i = 0; i < records.size(); ++i) {
        const auto &record = records.at(i);
        if (record.startsWith("## ")) {
            status.branch = QString::fromUtf8(record.sliced(3));
            continue;
        }
        if (record.size() < 4) {
            continue;
        }

        const char index = record.at(0);
        const char worktree = record.at(1);
        const QByteArray path = record.sliced(3);
        QByteArray original;
        if ((index == 'R' || index == 'C' || worktree == 'R' || worktree == 'C') && i + 1 < records.size()) {
            original = records.at(++i);
        }

        if (index == '?' && worktree == '?') {
            status.files.append({Group::Untracked, '?', path, {}});
        } else if (isConflict(index, worktree)) {
            status.files.append({Group::Conflicts, 'U', path, {}});
        } else {
            if (index != ' ') {
                status.files.append({Group::Staged, index, path, original});
            }
            if (worktree != ' ') {
                status.files.append({Group::Unstaged, worktree, path, original});
            }
        }
    }
    return status;
}
}
