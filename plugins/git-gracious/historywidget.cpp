// SPDX-License-Identifier: GPL-2.0-or-later

#include "historywidget.h"
#include "gitstatus.h"

#include <KLocalizedString>

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyledItemDelegate>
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
enum { ObjectRole = Qt::UserRole, ShortObjectRole, MessageRole, PathsRole };

class CommitDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {0, 2 * option.fontMetrics.height() + 2 * verticalPadding};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem row(option);
        initStyleOption(&row, index);
        const auto *style = row.widget ? row.widget->style() : QApplication::style();
        const QString text = index.data(Qt::DisplayRole).toString();
        const int separator = text.indexOf(u'\n');
        const QString subject = text.left(separator);
        const QString metadata = text.mid(separator + 1);
        const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &row, row.widget).adjusted(6, 0, -6, 0);
        row.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &row, painter, row.widget);

        const int lineHeight = row.fontMetrics.height();
        QRect line(textRect.left(), row.rect.top() + verticalPadding, textRect.width(), lineHeight);
        const bool enabled = row.state.testFlag(QStyle::State_Enabled);
        const bool selected = row.state.testFlag(QStyle::State_Selected);
        const auto alignment = QStyle::visualAlignment(row.direction, Qt::AlignVCenter | Qt::AlignLeading);
        QFont subjectFont(row.font);
        subjectFont.setBold(true);
        painter->save();
        painter->setClipRect(row.rect, Qt::IntersectClip);
        painter->setFont(subjectFont);
        style->drawItemText(painter, line, alignment, row.palette, enabled,
                            QFontMetrics(subjectFont).elidedText(subject, row.textElideMode, line.width()),
                            selected ? QPalette::HighlightedText : QPalette::Text);
        line.translate(0, lineHeight);
        painter->setFont(row.font);
        style->drawItemText(painter, line, alignment, row.palette, enabled,
                            row.fontMetrics.elidedText(metadata, row.textElideMode, line.width()),
                            selected ? QPalette::HighlightedText : QPalette::PlaceholderText);
        painter->restore();
    }

private:
    static constexpr int verticalPadding = 5;
};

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

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    m_commits = new QListWidget(splitter);
    m_commits->setAccessibleName(i18n("Commits"));
    m_commits->setItemDelegate(new CommitDelegate(m_commits));
    m_commits->setUniformItemSizes(true);
    m_commits->setAlternatingRowColors(true);
    m_commits->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_details = new QWidget(splitter);
    auto *detailLayout = new QVBoxLayout(m_details);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    m_message = new QPlainTextEdit(m_details);
    m_message->setAccessibleName(i18n("Full commit message"));
    m_message->setReadOnly(true);
    detailLayout->addWidget(m_message, 1);

    m_files = new QTreeWidget(m_details);
    m_files->setHeaderLabels({i18n("Changed File"), i18n("Status")});
    m_files->setRootIsDecorated(false);
    m_files->header()->setStretchLastSection(false);
    m_files->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_files->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    detailLayout->addWidget(m_files, 3);
    m_showPatch = new QPushButton(i18n("Show Diff"), m_details);
    detailLayout->addWidget(m_showPatch, 0, Qt::AlignLeft);

    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({360, 540});
    m_details->hide();
    layout->addWidget(splitter, 1);
    m_status = new QLabel(this);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    connect(m_refresh, &QPushButton::clicked, this, &HistoryWidget::refresh);
    connect(m_more, &QPushButton::clicked, this, &HistoryWidget::loadCommits);
    connect(m_branches, &QComboBox::currentIndexChanged, this, &HistoryWidget::selectBranch);
    connect(m_commits, &QListWidget::itemSelectionChanged, this, &HistoryWidget::selectCommit);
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
    {
        const QSignalBlocker blocker(m_commits);
        m_commits->clear();
    }
    selectCommit();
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
    const int loaded = m_commits->count();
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
            const QString shortObject = QString::fromLatin1(fields.at(start + 1));
            const QString author = QString::fromUtf8(fields.at(start + 2));
            const QString date = QString::fromLatin1(fields.at(start + 3));
            const QString subject = QString::fromUtf8(fields.at(start + 4));
            const QString metadata = i18n("%1 · %2 · %3", date, author, shortObject);
            auto *item = new QListWidgetItem(subject + u'\n' + metadata, m_commits);
            item->setData(ObjectRole, object);
            item->setData(ShortObjectRole, shortObject);
            item->setData(MessageRole, QString::fromUtf8(fields.at(start + 5)));
            item->setToolTip(QStringLiteral("<qt>%1<br>%2</qt>").arg(subject.toHtmlEscaped(),
                                                                     i18n("%1 · %2 · %3", date, author, object).toHtmlEscaped()));
        }
        if (m_commits->count() == 0) {
            m_status->setText(m_path.isEmpty() ? i18n("This branch has no commits.") : i18n("No commits found for this file on the selected branch."));
        }
    });
}

QListWidgetItem *HistoryWidget::selectedCommit() const
{
    return m_commits->selectedItems().value(0);
}

void HistoryWidget::selectCommit()
{
    const auto *item = selectedCommit();
    m_details->setVisible(item != nullptr);
    m_detailObject.clear();
    m_files->clear();
    if (!item) {
        m_message->clear();
        return;
    }

    m_message->setPlainText(item->data(MessageRole).toString());
    if (m_process) {
        return;
    }
    const QString object = item->data(ObjectRole).toString();
    m_detailObject = object;
    QStringList args = showArguments();
    args.append({QStringLiteral("--name-status"), QStringLiteral("-z"), object, QStringLiteral("--")});
    runGit(args, [this, object](const QByteArray &output) {
        const auto *current = selectedCommit();
        if (!current || current->data(ObjectRole).toString() != object) {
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
    const auto *commit = selectedCommit();
    if (m_process || !item || !commit) {
        return;
    }
    const QString object = commit->data(ObjectRole).toString();
    const QString shortObject = commit->data(ShortObjectRole).toString();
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
        const auto *current = selectedCommit();
        if (!m_process && current && current->data(ObjectRole).toString() != m_detailObject) {
            selectCommit();
        }
        updateControls();
    });
    m_status->setText(i18n("Loading history…"));
    updateControls();
    process->start(QStringLiteral("git"), gitArguments(arguments), QIODevice::ReadOnly);
}
}
