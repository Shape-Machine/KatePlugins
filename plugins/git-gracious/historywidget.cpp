// SPDX-License-Identifier: GPL-2.0-or-later

#include "historywidget.h"
#include "gitstatus.h"

#include <KLocalizedString>

#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <utility>

namespace GitGracious
{
namespace
{
constexpr int pageSize = 100;
constexpr char localPrefix[] = "refs/heads/";
constexpr char remotePrefix[] = "refs/remotes/";
enum { ObjectRole = Qt::UserRole, MessageRole, PathsRole };

QStringList showArguments()
{
    return {QStringLiteral("show"), QStringLiteral("--format="), QStringLiteral("--diff-merges=first-parent"),
            QStringLiteral("--root"), QStringLiteral("--color=never"), QStringLiteral("--no-ext-diff"), QStringLiteral("--no-textconv"),
            QStringLiteral("--no-notes"), QStringLiteral("--no-show-signature"), QStringLiteral("--find-renames")};
}
}

HistoryWidget::HistoryWidget(const QString &root, const QString &path, OpenPatch openPatch)
    : m_root(root)
    , m_path(path)
    , m_openPatch(std::move(openPatch))
{
    setWindowTitle(path.isEmpty() ? i18n("%1 — Branch History", QFileInfo(root).fileName())
                                  : i18n("%1 — File History", displayPath(QFileInfo(path).fileName().toUtf8())));
    auto *layout = new QVBoxLayout(this);
    auto *location = new QLabel(path.isEmpty() ? root : QDir(root).filePath(displayPath(path.toUtf8())), this);
    location->setTextFormat(Qt::PlainText);
    location->setTextInteractionFlags(Qt::TextSelectableByMouse);
    location->setWordWrap(true);
    layout->addWidget(location);

    auto *toolbar = new QHBoxLayout;
    auto *branchLabel = new QLabel(i18n("&Branch:"), this);
    m_branches = new QComboBox(this);
    m_branches->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    branchLabel->setBuddy(m_branches);
    m_refresh = new QPushButton(i18n("Refresh"), this);
    m_more = new QPushButton(i18n("Load More"), this);
    toolbar->addWidget(branchLabel);
    toolbar->addWidget(m_branches, 1);
    toolbar->addWidget(m_refresh);
    toolbar->addWidget(m_more);
    layout->addLayout(toolbar);

    auto *splitter = new QSplitter(Qt::Vertical, this);
    m_commits = new QTreeWidget(splitter);
    m_commits->setAccessibleName(i18n("Commits"));
    m_commits->setHeaderLabels({i18n("Subject"), i18n("Author"), i18n("Date"), i18n("Commit")});
    m_commits->setRootIsDecorated(false);
    m_commits->setUniformRowHeights(true);
    m_commits->setAlternatingRowColors(true);
    m_commits->header()->setStretchLastSection(false);
    m_commits->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column = 1; column < m_commits->columnCount(); ++column) {
        m_commits->header()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    }

    auto *detail = new QWidget(splitter);
    auto *detailLayout = new QVBoxLayout(detail);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    m_message = new QPlainTextEdit(detail);
    m_message->setAccessibleName(i18n("Full commit message"));
    m_message->setReadOnly(true);
    detailLayout->addWidget(m_message, 1);

    m_files = new QTreeWidget(detail);
    m_files->setHeaderLabels({i18n("Changed File"), i18n("Status")});
    m_files->setRootIsDecorated(false);
    m_files->header()->setStretchLastSection(false);
    m_files->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_files->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    detailLayout->addWidget(m_files, 1);
    m_showPatch = new QPushButton(i18n("Show Diff"), detail);
    detailLayout->addWidget(m_showPatch, 0, Qt::AlignLeft);

    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    layout->addWidget(splitter, 1);
    m_status = new QLabel(this);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    connect(m_refresh, &QPushButton::clicked, this, &HistoryWidget::refresh);
    connect(m_more, &QPushButton::clicked, this, &HistoryWidget::loadCommits);
    connect(m_branches, &QComboBox::currentIndexChanged, this, &HistoryWidget::selectBranch);
    connect(m_commits, &QTreeWidget::currentItemChanged, this, &HistoryWidget::selectCommit);
    connect(m_files, &QTreeWidget::currentItemChanged, this, &HistoryWidget::updateControls);
    connect(m_files, &QTreeWidget::itemActivated, this, &HistoryWidget::showPatch);
    connect(m_showPatch, &QPushButton::clicked, this, [this] { showPatch(m_files->currentItem()); });
    updateControls();
}

HistoryWidget::~HistoryWidget()
{
    if (m_process) {
        disconnect(m_process, nullptr, this, nullptr);
        m_process->kill();
        m_process->waitForFinished();
    }
}

void HistoryWidget::refresh()
{
    runGit({QStringLiteral("for-each-ref"), QStringLiteral("--sort=refname"),
            QStringLiteral("--format=%(refname)%00%(objectname)%00%(HEAD)%00%(symref)"),
            QStringLiteral("refs/heads"), QStringLiteral("refs/remotes")}, [this](const QByteArray &output) {
        const QSignalBlocker blocker(m_branches);
        const QString previous = m_branches->currentData(Qt::UserRole + 1).toString();
        m_branches->clear();
        int current = -1;
        for (const auto &line : output.split('\n')) {
            const auto fields = line.split('\0');
            if (fields.size() != 4) {
                continue;
            }
            const auto &ref = fields.at(0);
            const bool local = ref.startsWith(localPrefix);
            if (!local && !fields.at(3).isEmpty()) {
                continue;
            }
            if (fields.at(2) == "*") {
                current = m_branches->count();
            }
            const QString name = QString::fromUtf8(ref.mid((local ? sizeof(localPrefix) : sizeof(remotePrefix)) - 1));
            m_branches->addItem(local ? name : i18n("Remote — %1", name), QString::fromLatin1(fields.at(1)));
            m_branches->setItemData(m_branches->count() - 1, QString::fromUtf8(ref), Qt::UserRole + 1);
        }

        if (current >= 0) {
            const int previousIndex = m_branches->findData(previous, Qt::UserRole + 1);
            m_branches->setCurrentIndex(previousIndex >= 0 ? previousIndex : current);
            selectBranch();
        } else {
            runGit({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("--quiet"), QStringLiteral("HEAD")},
                   [this, previous](const QByteArray &head) {
                const QSignalBlocker blocker(m_branches);
                m_branches->insertItem(0, head.isEmpty() ? i18n("Current Branch (no commits)") : i18n("Detached HEAD"),
                                       QString::fromLatin1(head.trimmed()));
                m_branches->setItemData(0, QStringLiteral("HEAD"), Qt::UserRole + 1);
                const int previousIndex = m_branches->findData(previous, Qt::UserRole + 1);
                m_branches->setCurrentIndex(previousIndex >= 0 ? previousIndex : 0);
                selectBranch();
            }, true);
        }
    });
}

void HistoryWidget::selectBranch()
{
    m_commits->clear();
    clearDetails();
    m_hasMore = false;
    m_tip = m_branches->currentData().toString();
    m_historyPath = m_path;
    if (m_tip.isEmpty()) {
        m_status->setText(i18n("This branch has no commits."));
        updateControls();
        return;
    }
    if (m_path.isEmpty()) {
        loadCommits();
        return;
    }

    runGit({QStringLiteral("ls-tree"), QStringLiteral("-z"), m_tip, QStringLiteral("--"), m_path}, [this](const QByteArray &output) {
        if (!output.isEmpty()) {
            loadCommits();
            return;
        }
        // A staged rename can leave the editor path absent from committed history.
        runGit({QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-status"), QStringLiteral("-z"),
                QStringLiteral("--find-renames"), QStringLiteral("--diff-filter=R"), QStringLiteral("--")}, [this](const QByteArray &renames) {
            const auto fields = renames.split('\0');
            const QByteArray editorPath = m_path.toUtf8();
            for (qsizetype i = 0; i + 2 < fields.size(); i += 3) {
                if (fields.at(i + 2) == editorPath) {
                    m_historyPath = QString::fromUtf8(fields.at(i + 1));
                    if (m_historyPath.toUtf8() != fields.at(i + 1)) {
                        m_status->setText(i18n("The original file name cannot be passed to Git as text."));
                        return;
                    }
                    break;
                }
            }
            loadCommits();
        });
    });
}

void HistoryWidget::loadCommits()
{
    if (m_tip.isEmpty()) {
        return;
    }
    const int loaded = m_commits->topLevelItemCount();
    // --skip with --follow can omit the rename events needed to find earlier commits.
    const int skip = m_historyPath.isEmpty() ? loaded : 0;
    QStringList args{QStringLiteral("log"), QStringLiteral("--no-patch"), QStringLiteral("--no-notes"),
                     QStringLiteral("--no-show-signature"), QStringLiteral("--no-decorate"), QStringLiteral("--color=never"),
                     QStringLiteral("--encoding=UTF-8"), QStringLiteral("-z"),
                     QStringLiteral("--format=%H%x00%h%x00%an%x00%as%x00%s%x00%B"),
                     QStringLiteral("--skip=%1").arg(skip), QStringLiteral("--max-count=%1").arg(loaded - skip + pageSize + 1)};
    if (m_historyPath.isEmpty()) {
        args.append(QStringLiteral("--no-follow"));
    } else {
        args.append({QStringLiteral("--follow"), QStringLiteral("--find-renames")});
    }
    args.append({m_tip, QStringLiteral("--")});
    if (!m_historyPath.isEmpty()) {
        args.append(m_historyPath);
    }
    runGit(args, [this, loaded, skip](const QByteArray &output) {
        const auto fields = output.split('\0');
        const int count = (fields.size() - 1) / 6;
        m_hasMore = count > loaded - skip + pageSize;
        for (int row = loaded - skip; row < count && row < loaded - skip + pageSize; ++row) {
            const qsizetype start = row * 6;
            const QString object = QString::fromLatin1(fields.at(start));
            auto *item = new QTreeWidgetItem(m_commits, {QString::fromUtf8(fields.at(start + 4)), QString::fromUtf8(fields.at(start + 2)),
                                                         QString::fromLatin1(fields.at(start + 3)), QString::fromLatin1(fields.at(start + 1))});
            item->setData(0, ObjectRole, object);
            item->setData(0, MessageRole, QString::fromUtf8(fields.at(start + 5)));
            item->setToolTip(0, item->text(0));
            item->setToolTip(3, object);
        }
        if (m_commits->topLevelItemCount() == 0) {
            m_status->setText(m_path.isEmpty() ? i18n("This branch has no commits.") : i18n("No commits found for this file on the selected branch."));
        } else if (loaded == 0) {
            m_commits->setCurrentItem(m_commits->topLevelItem(0));
        }
    });
}

void HistoryWidget::clearDetails()
{
    m_detailObject.clear();
    m_message->clear();
    m_files->clear();
}

void HistoryWidget::selectCommit(QTreeWidgetItem *item)
{
    if (m_process) {
        return;
    }
    clearDetails();
    if (!item) {
        return;
    }

    m_message->setPlainText(item->data(0, MessageRole).toString());
    const QString object = item->data(0, ObjectRole).toString();
    m_detailObject = object;
    QStringList args = showArguments();
    args.append({QStringLiteral("--name-status"), QStringLiteral("-z"), object, QStringLiteral("--")});
    runGit(args, [this, object](const QByteArray &output) {
        const auto *current = m_commits->currentItem();
        if (!current || current->data(0, ObjectRole).toString() != object) {
            return;
        }
        const auto fields = output.split('\0');
        for (qsizetype i = 0; i + 1 < fields.size(); ++i) {
            const QByteArray status = fields.at(i);
            const QByteArray path = fields.at(++i);
            if (status.isEmpty() || path.isEmpty()) {
                break;
            }
            QList<QByteArray> paths{path};
            QString name = displayPath(path);
            if ((status.startsWith('R') || status.startsWith('C')) && i + 1 < fields.size()) {
                paths.append(fields.at(++i));
                name = i18n("%1 → %2", name, displayPath(paths.last()));
            }
            auto *file = new QTreeWidgetItem(m_files, {name, QString::fromLatin1(status)});
            file->setData(0, PathsRole, QVariant::fromValue(paths));
            file->setToolTip(0, name);
        }
        m_files->setCurrentItem(m_files->topLevelItem(0));
    });
}

void HistoryWidget::showPatch(QTreeWidgetItem *item)
{
    if (m_process || !item || !m_commits->currentItem()) {
        return;
    }
    const QString object = m_commits->currentItem()->data(0, ObjectRole).toString();
    const QString shortObject = m_commits->currentItem()->text(3);
    const auto paths = item->data(0, PathsRole).value<QList<QByteArray>>();
    QStringList args = showArguments();
    args.append({QStringLiteral("--patch"), QStringLiteral("--output-indicator-old=-"), QStringLiteral("--output-indicator-new=+"),
                 QStringLiteral("--output-indicator-context= "), object, QStringLiteral("--")});
    for (const auto &path : paths) {
        const QString decoded = QString::fromUtf8(path);
        if (decoded.toUtf8() != path) {
            m_status->setText(i18n("This file name cannot be passed to Git as text."));
            return;
        }
        args.append(decoded);
    }

    const QString pathLabel = QDir(m_root).filePath(item->text(0));
    const QString title = i18n("%1 — %2", displayPath(paths.last().split('/').last()), shortObject);
    const QByteArray key = m_root.toUtf8() + '\0' + "history" + '\0' + object.toLatin1() + '\0' + paths.last();
    runGit(args, [this, key, title, pathLabel, shortObject](const QByteArray &output) {
        m_openPatch(key, title, pathLabel, i18n("Changes in %1", shortObject), output);
    });
}

void HistoryWidget::updateControls()
{
    const bool ready = !m_process;
    m_branches->setEnabled(ready && m_branches->count() > 0);
    m_files->setEnabled(ready);
    m_refresh->setEnabled(ready);
    m_more->setEnabled(ready && m_hasMore);
    m_showPatch->setEnabled(ready && m_files->currentItem());
    m_status->setVisible(!m_status->text().isEmpty());
}

void HistoryWidget::runGit(const QStringList &arguments, std::function<void(const QByteArray &)> success, bool allowMissingHead)
{
    auto *process = new QProcess(this);
    m_process = process;
    process->setWorkingDirectory(m_root);
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_process = nullptr;
            m_status->setText(process->errorString());
            process->deleteLater();
            updateControls();
        }
    });
    connect(process, &QProcess::finished, this, [this, process, success = std::move(success), allowMissingHead](int code, QProcess::ExitStatus status) {
        m_process = nullptr;
        process->deleteLater();
        const QString error = QString::fromUtf8(process->readAllStandardError()).trimmed();
        if (status == QProcess::NormalExit && (code == 0 || (allowMissingHead && code == 1 && error.isEmpty()))) {
            m_status->clear();
            success(process->readAllStandardOutput());
        } else {
            m_status->setText(error.isEmpty() ? i18n("Git exited with code %1.", code) : error);
        }
        const auto *current = m_commits->currentItem();
        if (!m_process && current && current->data(0, ObjectRole).toString() != m_detailObject) {
            selectCommit(m_commits->currentItem());
        }
        updateControls();
    });
    m_status->setText(i18n("Loading history…"));
    updateControls();
    process->start(QStringLiteral("git"), gitArguments(arguments), QIODevice::ReadOnly);
}
}
