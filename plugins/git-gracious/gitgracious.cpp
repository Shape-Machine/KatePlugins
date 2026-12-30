// SPDX-License-Identifier: GPL-2.0-or-later

#include "commitdialog.h"
#include "diffwidget.h"
#include "foldermenu.h"
#include "gitstatus.h"
#include "historywidget.h"

#include <KActionCollection>
#include <KColorScheme>
#include <KLocalizedString>
#include <KPluginFactory>
#include <KTextEditor/Document>
#include <KTextEditor/MainWindow>
#include <KTextEditor/Plugin>
#include <KTextEditor/View>
#include <KToolBar>
#include <KXMLGUIClient>
#include <KXMLGUIFactory>

#include <QApplication>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <functional>
#include <memory>
#include <utility>

namespace
{
using namespace GitGracious;

enum ItemRole { RootRole = Qt::UserRole, GroupRole, PathRole, OriginalPathRole, ChangeRole, SecondaryTextRole };
const Group groups[] = {Group::Staged, Group::Unstaged, Group::Untracked, Group::Conflicts};

QString pluginName()
{
    return i18n("Shape Machine Git Gracious");
}

Group itemGroup(const QTreeWidgetItem *item)
{
    return static_cast<Group>(item->data(0, GroupRole).toInt());
}

QString itemRoot(const QTreeWidgetItem *item)
{
    return item->data(0, RootRole).toString();
}

QString groupName(Group group, qsizetype count)
{
    switch (group) {
    case Group::Staged: return i18n("Staged (%1)", count);
    case Group::Unstaged: return i18n("Unstaged (%1)", count);
    case Group::Untracked: return i18n("Untracked (%1)", count);
    case Group::Conflicts: return i18n("Conflicts (%1)", count);
    case Group::Repository: return {};
    }
    return {};
}

QString changeName(char code)
{
    switch (code) {
    case 'A': return i18n("Added");
    case 'M': return i18n("Modified");
    case 'D': return i18n("Deleted");
    case 'R': return i18n("Renamed");
    case 'C': return i18n("Copied");
    case 'T': return i18n("Type changed");
    case 'U': return i18n("Conflicted");
    case '?': return i18n("Untracked");
    default: return QString(QChar::fromLatin1(code));
    }
}

QByteArray itemKey(const QTreeWidgetItem *item)
{
    return itemRoot(item).toUtf8() + '\0' + QByteArray::number(static_cast<int>(itemGroup(item))) + '\0'
        + item->data(0, PathRole).toByteArray();
}

struct Selection {
    QString root;
    QSet<QByteArray> stage;
    QSet<QByteArray> unstage;
};

class RepositoryDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QString detail = index.data(SecondaryTextRole).toString();
        if (detail.isEmpty()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        QStyleOptionViewItem item(option);
        initStyleOption(&item, index);
        const auto *style = item.widget ? item.widget->style() : QApplication::style();
        const QRect label = style->subElementRect(QStyle::SE_ItemViewItemText, &item, item.widget).adjusted(3, 0, -3, 0);
        const QString primary = item.fontMetrics.elidedText(item.text, Qt::ElideRight, label.width());
        const int offset = item.fontMetrics.horizontalAdvance(primary) + 10;
        item.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &item, painter, item.widget);

        painter->save();
        painter->setClipRect(label, Qt::IntersectClip);
        painter->setFont(item.font);
        const bool selected = item.state.testFlag(QStyle::State_Selected);
        const bool enabled = item.state.testFlag(QStyle::State_Enabled);
        const auto primaryRole = selected ? QPalette::HighlightedText : QPalette::Text;
        const auto alignment = QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter);
        style->drawItemText(painter, label, alignment, item.palette, enabled, primary, primaryRole);
        if (offset < label.width()) {
            QFont secondaryFont = item.font;
            secondaryFont.setBold(false);
            painter->setFont(secondaryFont);
            const auto secondaryRole = selected ? QPalette::HighlightedText : QPalette::PlaceholderText;
            const QRect secondary = QStyle::visualRect(item.direction, label, label.adjusted(offset, 0, 0, 0));
            const QString text = QFontMetrics(secondaryFont).elidedText(detail, Qt::ElideRight, secondary.width());
            style->drawItemText(painter, secondary, alignment, item.palette, enabled, text, secondaryRole);
        }
        painter->restore();
    }
};

class GitGraciousView final : public QObject, public KXMLGUIClient
{
public:
    GitGraciousView(KTextEditor::Plugin *plugin, KTextEditor::MainWindow *window)
        : m_window(window)
        , m_panel(window->createToolView(plugin, QStringLiteral("kateplugins_git_gracious"),
                                         KTextEditor::MainWindow::Left, QIcon::fromTheme(QStringLiteral("vcs-branch")), i18n("Git Gracious")))
    {
        if (!m_panel) {
            return;
        }

        // Kate manages the tool view layout and embeds its child widget.
        auto *content = new QWidget(m_panel);
        auto *layout = new QVBoxLayout(content);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        // Match Kate's Filesystem sidebar and use the active style's button icon size.
        auto *toolbar = new KToolBar(content);
        toolbar->setMovable(false);
        toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
        toolbar->setContextMenuPolicy(Qt::NoContextMenu);
        toolbar->layout()->setContentsMargins(0, 0, 0, 0);
        const int iconSize = content->style()->pixelMetric(QStyle::PM_ButtonIconSize, nullptr, content);
        toolbar->setIconSize(QSize(iconSize, iconSize));
        auto *browse = toolbar->addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")), i18n("Select Repository Folder…"),
                                          this, [this] { selectFolder(); });
        browse->setMenu(new FolderMenu(toolbar, browse, [this](const QString &folder) { openFolder(folder); }));
        if (auto *button = qobject_cast<QToolButton *>(toolbar->widgetForAction(browse))) {
            button->setPopupMode(QToolButton::MenuButtonPopup);
        }
        m_stage = toolbar->addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Stage"), this, [this] { changeIndex(true); });
        m_unstage = toolbar->addAction(QIcon::fromTheme(QStringLiteral("list-remove")), i18n("Unstage"), this, [this] { changeIndex(false); });
        m_commit = toolbar->addAction(QIcon::fromTheme(QStringLiteral("vcs-commit")), i18n("Commit…"), this, [this] { commit(); });
        m_history = toolbar->addAction(QIcon::fromTheme(QStringLiteral("view-history"), QIcon::fromTheme(QStringLiteral("document-open-recent"))),
                                       i18n("Show History"), this, [this] {
            if (const auto *item = historyItem()) {
                openHistory(itemRoot(item), item->data(0, PathRole).toByteArray());
            }
        });
        m_refresh = toolbar->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), i18n("Refresh"), this, [this] {
            refreshPanel();
        });
        layout->addWidget(toolbar);

        m_pages = new QStackedWidget(content);
        m_tree = new QTreeWidget(m_pages);
        m_tree->setHeaderLabels({i18n("Repository / File"), i18n("Status")});
        m_tree->header()->setStretchLastSection(false);
        m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_tree->header()->setSectionResizeMode(1, QHeaderView::Fixed);
        m_tree->header()->resizeSection(1, m_tree->header()->fontMetrics().horizontalAdvance(i18n("Status")) + 16);
        m_tree->headerItem()->setTextAlignment(1, Qt::AlignCenter);
        m_tree->setItemDelegateForColumn(0, new RepositoryDelegate(m_tree));
        m_tree->setAlternatingRowColors(true);
        m_tree->setUniformRowHeights(true);
        m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_pages->addWidget(m_tree);
        m_folderList = new FolderList(m_pages, [this](const QString &folder) { openFolder(folder); });
        m_pages->addWidget(m_folderList);
        layout->addWidget(m_pages, 1);

        m_status = new QLabel(content);
        m_status->setTextFormat(Qt::PlainText);
        m_status->setWordWrap(true);
        m_status->setMargin(4);
        layout->addWidget(m_status);

        m_currentFileHistory = actionCollection()->addAction(QStringLiteral("kateplugins_git_gracious_current_file_history"));
        m_currentFileHistory->setText(i18n("Show History for Current File"));
        connect(m_currentFileHistory, &QAction::triggered, this, &GitGraciousView::showCurrentFileHistory);
        setXMLFile(QStringLiteral(":/kateplugins/git-gracious/gitgraciousui.rc"));
        if (auto *guiFactory = m_window->guiFactory()) {
            guiFactory->addClient(this);
        }

        m_panel->installEventFilter(this);
        connect(&m_poll, &QTimer::timeout, this, [this] { refresh(false); });
        m_poll.start(2500);
        connect(&m_scan, &QFutureWatcher<Snapshot>::finished, this, [this] { finishRefresh(); });
        connect(m_window, &KTextEditor::MainWindow::widgetRemoved, this, [this](QWidget *widget) {
            m_diffTabs.removeIf([widget](auto it) { return !it.value() || it.value() == widget; });
            m_historyTabs.removeIf([widget](auto it) { return !it.value() || it.value() == widget; });
        });
        connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this] { updateActions(); });
        connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) { showDiff(item); });
        auto *openDiff = new QAction(m_tree);
        openDiff->setShortcuts({QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)});
        openDiff->setShortcutContext(Qt::WidgetShortcut);
        m_tree->addAction(openDiff);
        connect(openDiff, &QAction::triggered, this, [this] {
            if (auto *item = m_tree->currentItem()) {
                if (item->childCount()) {
                    item->setExpanded(!item->isExpanded());
                } else {
                    showDiff(item);
                }
            }
        });
        connect(m_tree, &QWidget::customContextMenuRequested, this, [this](const QPoint &point) { showMenu(point); });
        updateStatus();
        updateActions();
    }

    ~GitGraciousView() override
    {
        if (factory()) {
            factory()->removeClient(this);
        }
        if (m_command) {
            disconnect(m_command, nullptr, this, nullptr);
        }
        const auto histories = std::exchange(m_historyTabs, {});
        for (const auto &tab : histories) {
            if (tab) {
                m_window->removeWidget(tab);
            }
        }
        const auto tabs = std::exchange(m_diffTabs, {});
        for (const auto &tab : tabs) {
            if (tab) {
                m_window->removeWidget(tab);
            }
        }
        delete m_panel;
    }

private:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_panel && event->type() == QEvent::Show) {
            QTimer::singleShot(0, this, &GitGraciousView::refreshPanel);
        }
        return QObject::eventFilter(watched, event);
    }

    void selectFolder()
    {
        auto *dialog = new QFileDialog(m_panel);
        // Use Qt's local folder browser consistently across desktop dialog backends.
        dialog->setOptions(QFileDialog::DontUseNativeDialog | QFileDialog::ShowDirsOnly);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(i18n("Select Repository Folder"));
        dialog->setFileMode(QFileDialog::Directory);
        dialog->setDirectory(m_folder.isEmpty() ? QDir::homePath() : m_folder);
        connect(dialog, &QFileDialog::fileSelected, this, &GitGraciousView::openFolder);
        dialog->open();
    }

    void openFolder(const QString &path)
    {
        const QFileInfo directory(path);
        const QString folder = directory.isDir() ? directory.canonicalFilePath() : QString();
        if (folder.isEmpty()) {
            showError(i18n("The selected folder could not be opened."));
            return;
        }
        if (folder != m_folder) {
            m_folder = folder;
            ++m_folderRevision;
            m_repositories.clear();
            m_snapshotError.clear();
            m_tree->clear();
            m_discoverPending = true;
            updateStatus();
        }
        m_rememberFolder = true;
        updateActions();
        refresh(true);
    }

    void refreshPanel()
    {
        if (m_panel->isVisible() && m_pages->currentWidget() == m_folderList) {
            m_folderList->refresh();
        }
        refresh(true);
    }

    void refresh(bool discover)
    {
        if (m_folder.isEmpty() || !m_panel->isVisible()) {
            return;
        }

        m_discoverPending |= discover;
        if (m_scanning || m_command) {
            return;
        }

        QStringList roots;
        for (const Repository &repo : std::as_const(m_repositories)) {
            roots.append(repo.root);
        }
        const bool discoverRoots = std::exchange(m_discoverPending, false);
        if (discoverRoots) {
            m_status->setText(i18n("Checking %1…", QDir::toNativeSeparators(m_folder)));
        }
        m_scanRevision = m_folderRevision;
        m_scanning = true;
        m_scan.setFuture(QtConcurrent::run(readSnapshot, m_folder, roots, discoverRoots));
        updateActions();
    }

    void finishRefresh()
    {
        m_scanning = false;
        if (m_scanRevision == m_folderRevision && !m_command) {
            Snapshot snapshot = m_scan.result();
            if (m_rememberFolder) {
                for (const auto &repository : std::as_const(snapshot.repositories)) {
                    if (repository.error.isEmpty()) {
                        FolderMenu::remember(m_folder);
                        m_rememberFolder = false;
                        break;
                    }
                }
            }
            if (snapshot.repositories != m_repositories) {
                m_repositories = std::move(snapshot.repositories);
                populateTree();
            }
            m_snapshotError = std::move(snapshot.error);
            m_refreshAfterCommand = false;
            updateStatus();
        }
        updateActions();
        if (m_discoverPending || m_refreshAfterCommand) {
            refresh(false);
        }
    }

    void updateStatus()
    {
        QWidget *page = m_repositories.isEmpty() ? static_cast<QWidget *>(m_folderList) : m_tree;
        if (m_pages->currentWidget() != page) {
            m_pages->setCurrentWidget(page);
            if (m_folderList->isVisible()) {
                m_folderList->refresh();
            }
        }

        m_status->setToolTip(m_folder);
        if (m_folder.isEmpty()) {
            m_status->setText(i18n("Select a repository folder to see Git status."));
        } else if (m_discoverPending) {
            m_status->setText(i18n("Checking %1…", QDir::toNativeSeparators(m_folder)));
        } else if (!m_snapshotError.isEmpty()) {
            m_status->setText(m_snapshotError);
        } else if (m_repositories.isEmpty()) {
            m_status->setText(i18n("No Git repositories found in %1.", QDir::toNativeSeparators(m_folder)));
        } else {
            m_status->setText(QDir::toNativeSeparators(m_folder));
        }
    }

    void populateTree()
    {
        const QSignalBlocker blocker(m_tree);
        QSet<QByteArray> collapsed;
        QSet<QByteArray> selected;
        QSet<QString> previousRepositories;
        const QByteArray current = m_tree->currentItem() ? itemKey(m_tree->currentItem()) : QByteArray();
        const QString currentRoot = m_tree->currentItem() ? itemRoot(m_tree->currentItem()) : QString();
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
            if (!(*it)->parent()) {
                previousRepositories.insert(itemRoot(*it));
            }
            if ((*it)->childCount() && !(*it)->isExpanded()) {
                collapsed.insert(itemKey(*it));
            }
            if ((*it)->isSelected()) {
                selected.insert(itemKey(*it));
            }
        }
        const int scroll = m_tree->verticalScrollBar()->value();
        m_tree->clear();

        QTreeWidgetItem *previousRepo = nullptr;
        const QDir folder(m_folder);
        const auto repoIcon = QIcon::fromTheme(QStringLiteral("folder-git"), QIcon::fromTheme(QStringLiteral("folder")));
        const KColorScheme colors(QPalette::Active, KColorScheme::View);
        for (const Repository &repo : std::as_const(m_repositories)) {
            const auto status = parseStatus(repo.status);
            const QString name = QFileInfo(repo.root).fileName();
            auto *repoItem = new QTreeWidgetItem(m_tree, {name.isEmpty() ? repo.root : name});
            repoItem->setData(0, RootRole, repo.root);
            repoItem->setIcon(0, repoIcon);
            QString branch = status.branch.section(QStringLiteral("..."), 0, 0);
            const QString unbornPrefix = QStringLiteral("No commits yet on "); // Git's porcelain branch header.
            if (branch.startsWith(unbornPrefix)) {
                branch.remove(0, unbornPrefix.size());
            }
            const QString location = QFileInfo(folder.relativeFilePath(repo.root)).path();
            if (location != QLatin1String(".")) {
                branch = branch.isEmpty() ? location : i18n("%1 · %2", branch, location);
            }
            repoItem->setData(0, SecondaryTextRole, branch);
            repoItem->setData(0, Qt::AccessibleDescriptionRole, status.branch);
            if (repo.root == currentRoot) {
                previousRepo = repoItem;
            }
            const QString detail = repo.error.isEmpty() ? status.branch : repo.error;
            repoItem->setToolTip(0, detail.isEmpty() ? repo.root : repo.root + QLatin1Char('\n') + detail);
            auto font = repoItem->font(0);
            font.setBold(true);
            repoItem->setFont(0, font);

            if (!repo.error.isEmpty() || status.files.isEmpty()) {
                auto *message = new QTreeWidgetItem(repoItem, {repo.error.isEmpty() ? i18n("Working tree clean") : repo.error});
                message->setFirstColumnSpanned(true);
                message->setFlags(message->flags() & ~Qt::ItemIsSelectable);
                message->setToolTip(0, message->text(0));
            }

            for (const Group group : groups) {
                QTreeWidgetItem *header = nullptr;
                int count = 0;
                for (const FileChange &file : status.files) {
                    if (file.group != group) {
                        continue;
                    }
                    if (!header) {
                        header = new QTreeWidgetItem(repoItem);
                        header->setData(0, RootRole, repo.root);
                        header->setData(0, GroupRole, static_cast<int>(group));
                        header->setFont(0, font);
                    }

                    const QString path = displayPath(file.path);
                    const bool moved = !file.originalPath.isEmpty() && (file.code == 'R' || file.code == 'C');
                    const QString fullPath = moved ? i18n("%1 → %2", displayPath(file.originalPath), path) : path;
                    const QFileInfo filePath(path);
                    auto *item = new QTreeWidgetItem(header, {filePath.fileName(), QString(QChar::fromLatin1(file.code))});
                    item->setData(0, RootRole, repo.root);
                    item->setData(0, GroupRole, static_cast<int>(group));
                    item->setData(0, PathRole, file.path);
                    item->setData(0, OriginalPathRole, file.originalPath);
                    item->setData(0, ChangeRole, static_cast<int>(file.code));
                    const QString parentFolder = filePath.path();
                    if (parentFolder != QLatin1String(".")) {
                        item->setData(0, SecondaryTextRole, parentFolder);
                    }
                    item->setToolTip(0, fullPath);
                    item->setData(0, Qt::AccessibleDescriptionRole, fullPath);
                    const QString statusName = changeName(file.code);
                    item->setTextAlignment(1, Qt::AlignCenter);
                    item->setToolTip(1, statusName);
                    item->setData(1, Qt::AccessibleTextRole, statusName);
                    if (file.code == 'A' || file.code == '?' || file.code == 'D' || file.code == 'U') {
                        item->setForeground(1, colors.foreground(file.code == 'D' || file.code == 'U' ? KColorScheme::NegativeText
                                                                                                     : KColorScheme::PositiveText));
                    }
                    ++count;
                }
                if (header) {
                    header->setText(0, groupName(group, count));
                }
            }
        }

        for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
            const QByteArray key = itemKey(*it);
            if ((*it)->childCount()) {
                const bool newSecondaryRepo = !(*it)->parent() && *it != m_tree->topLevelItem(0) && !previousRepositories.contains(itemRoot(*it));
                (*it)->setExpanded(!newSecondaryRepo && !collapsed.contains(key));
            }
            (*it)->setSelected(selected.contains(key));
            if (!current.isEmpty() && key == current) {
                m_tree->setCurrentItem(*it, 0, QItemSelectionModel::NoUpdate);
            }
        }
        if (m_tree->selectedItems().isEmpty() && m_tree->topLevelItemCount()) {
            m_tree->setCurrentItem(previousRepo ? previousRepo : m_tree->topLevelItem(0));
        }
        m_tree->verticalScrollBar()->setValue(scroll);
    }

    Selection selection() const
    {
        Selection result;
        for (const auto *item : m_tree->selectedItems()) {
            const QString root = itemRoot(item);
            if (!result.root.isEmpty() && result.root != root) {
                return {};
            }
            result.root = root;
            if (itemGroup(item) == Group::Repository) {
                continue;
            }

            const auto collect = [&result](const QTreeWidgetItem *file) {
                auto &paths = itemGroup(file) == Group::Staged ? result.unstage : result.stage;
                paths.insert(file->data(0, PathRole).toByteArray());
                if (file->data(0, ChangeRole).toInt() == 'R') {
                    paths.insert(file->data(0, OriginalPathRole).toByteArray());
                }
            };
            if (item->childCount()) {
                for (int i = 0; i < item->childCount(); ++i) {
                    collect(item->child(i));
                }
            } else {
                collect(item);
            }
        }
        return result;
    }

    int stagedCount(const QString &root) const
    {
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            const auto *repo = m_tree->topLevelItem(i);
            if (itemRoot(repo) == root) {
                for (int j = 0; j < repo->childCount(); ++j) {
                    if (itemGroup(repo->child(j)) == Group::Staged) {
                        return repo->child(j)->childCount();
                    }
                }
            }
        }
        return 0;
    }

    const QTreeWidgetItem *historyItem() const
    {
        const auto items = m_tree->selectedItems();
        if (items.size() != 1) {
            return nullptr;
        }
        const auto *item = items.first();
        return itemGroup(item) == Group::Repository || !item->data(0, PathRole).toByteArray().isEmpty() ? item : nullptr;
    }

    void updateActions()
    {
        const Selection chosen = selection();
        const bool ready = !m_command && !m_refreshAfterCommand;
        m_stage->setEnabled(ready && !chosen.stage.isEmpty());
        m_unstage->setEnabled(ready && !chosen.unstage.isEmpty());
        m_commit->setEnabled(ready && stagedCount(chosen.root) > 0);
        m_history->setEnabled(!m_command && historyItem());
        m_refresh->setEnabled(!m_command);
        m_currentFileHistory->setEnabled(!m_command);
    }

    void showMenu(const QPoint &point)
    {
        auto *item = m_tree->itemAt(point);
        if (!item || !(item->flags() & Qt::ItemIsSelectable)) {
            return;
        }
        if (!item->isSelected()) {
            m_tree->setCurrentItem(item);
        }

        QMenu menu(m_tree);
        const QByteArray path = item->data(0, PathRole).toByteArray();
        const QString root = itemRoot(item);
        if (!path.isEmpty()) {
            auto *diff = menu.addAction(i18n("Show Diff"));
            diff->setEnabled(!m_command);
            connect(diff, &QAction::triggered, this, [this, key = itemKey(item)] {
                for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
                    if (itemKey(*it) == key) {
                        showDiff(*it);
                        break;
                    }
                }
            });
            auto *history = menu.addAction(i18n("Show File History…"));
            connect(history, &QAction::triggered, this, [this, root, path] { openHistory(root, path); });
            menu.addSeparator();
        } else if (itemGroup(item) == Group::Repository) {
            auto *history = menu.addAction(i18n("Show Branch History…"));
            connect(history, &QAction::triggered, this, [this, root] { openHistory(root); });
            menu.addSeparator();
        }
        menu.addAction(m_stage);
        menu.addAction(m_unstage);
        menu.addAction(m_commit);
        menu.exec(m_tree->viewport()->mapToGlobal(point));
    }

    void changeIndex(bool stage)
    {
        const Selection chosen = selection();
        const auto &paths = stage ? chosen.stage : chosen.unstage;
        if (paths.isEmpty()) {
            return;
        }

        QByteArray input;
        for (const QByteArray &path : paths) {
            input.append(path);
            input.append('\0');
        }
        const QStringList command = stage ? QStringList{QStringLiteral("add")}
                                          : QStringList{QStringLiteral("reset"), QStringLiteral("--quiet")};
        runCommand(chosen.root,
                   command + QStringList{QStringLiteral("--pathspec-from-file=-"), QStringLiteral("--pathspec-file-nul")},
                   input, {}, true);
    }

    void commit()
    {
        const QString root = selection().root;
        const int count = stagedCount(root);
        if (!count || m_command || m_commitDialog) {
            return;
        }

        auto *dialog = new CommitDialog(root, count, m_panel);
        m_commitDialog = dialog;
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &CommitDialog::commitRequested, this, [this, dialog, root](const QString &message) {
            if (m_command) {
                return;
            }
            dialog->setSubmitting(true);
            const QPointer<CommitDialog> activeDialog(dialog);
            runCommand(root, {QStringLiteral("commit"), QStringLiteral("-F"), QStringLiteral("-")}, message.toUtf8(),
                       [activeDialog](const QByteArray &) {
                if (activeDialog) {
                    activeDialog->accept();
                }
            }, true, false, [activeDialog](const QString &error) {
                if (activeDialog) {
                    activeDialog->showFailure(error);
                }
            });
        });
        dialog->open();
    }

    void showCurrentFileHistory()
    {
        const auto *view = m_window->activeView();
        if (!view || !view->document()->url().isLocalFile()) {
            showError(i18n("Open a local file to see its Git history."));
            return;
        }
        const QFileInfo file(view->document()->url().toLocalFile());
        const QString directory = file.dir().canonicalPath();
        if (directory.isEmpty()) {
            showError(i18n("The file’s directory could not be opened."));
            return;
        }
        runCommand(directory, {QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel")}, {},
                   [this, path = QDir(directory).filePath(file.fileName())](const QByteArray &output) {
            const QString root = QString::fromUtf8(output.chopped(1));
            const QString relativePath = QDir(root).relativeFilePath(path);
            if (root.isEmpty() || QDir::isAbsolutePath(relativePath) || relativePath.startsWith(QLatin1String("../"))) {
                showError(i18n("The file is outside the Git worktree."));
                return;
            }
            openHistory(root, relativePath.toUtf8());
        }, false);
    }

    void openHistory(const QString &root, const QByteArray &path = {})
    {
        const QString name = QString::fromUtf8(path);
        if (name.toUtf8() != path) {
            showError(i18n("This file name cannot be passed to Git as text."));
            return;
        }
        const QByteArray key = root.toUtf8() + '\0' + path;
        auto *tab = m_historyTabs.value(key).data();
        if (!tab) {
            auto widget = std::make_unique<HistoryWidget>(root, name,
                [this](const QByteArray &patchKey, const QString &title, const QString &label, const QString &comparison, const QByteArray &patch) {
                    openDiffTab(patchKey, title, label, comparison, patch);
                });
            if (!m_window->addWidget(widget.get())) {
                showError(i18n("Kate could not open the history tab."));
                return;
            }
            tab = widget.release();
            m_historyTabs.insert(key, tab);
            tab->refresh();
        }
        m_window->activateWidget(tab);
    }

    void showDiff(const QTreeWidgetItem *item)
    {
        const QByteArray path = item->data(0, PathRole).toByteArray();
        if (path.isEmpty() || m_command) {
            return;
        }

        const Group group = itemGroup(item);
        QStringList arguments{QStringLiteral("diff"), QStringLiteral("--patch"), QStringLiteral("--no-color"),
                              QStringLiteral("--no-ext-diff"), QStringLiteral("--no-textconv"), QStringLiteral("--output-indicator-old=-"),
                              QStringLiteral("--output-indicator-new=+"), QStringLiteral("--output-indicator-context= ")};
        QString comparison = i18n("Index → Working Tree");
        QString section = i18n("Unstaged Diff");
        if (group == Group::Staged) {
            arguments.append(QStringLiteral("--cached"));
            comparison = i18n("HEAD → Index");
            section = i18n("Staged Diff");
        } else if (group == Group::Untracked) {
            arguments.append(QStringLiteral("--no-index"));
            comparison = i18n("Empty File → Working Tree");
            section = i18n("Untracked Diff");
        } else if (group == Group::Conflicts) {
            arguments.append(QStringLiteral("--ours"));
            comparison = i18n("Ours → Working Tree");
            section = i18n("Conflict Diff");
        }

        arguments.append(QStringLiteral("--"));
        if (group == Group::Untracked) {
            arguments.append(QProcess::nullDevice());
        }
        const QByteArray original = item->data(0, OriginalPathRole).toByteArray();
        const QString originalName = QString::fromUtf8(original);
        const QString name = QString::fromUtf8(path);
        if (name.toUtf8() != path || originalName.toUtf8() != original) {
            showError(i18n("This file name cannot be passed to Git as text."));
            return;
        }
        if (item->data(0, ChangeRole).toInt() == 'R' && !original.isEmpty()) {
            arguments.append(originalName);
        }
        // Git's no-index diff treats a lone dash as standard input.
        arguments.append(group == Group::Untracked && name == QLatin1String("-") ? QStringLiteral("./-") : name);
        const QString pathLabel = QDir(itemRoot(item)).filePath(displayPath(path));
        const QString title = i18n("%1 — %2", QFileInfo(displayPath(path)).fileName(), section);
        runCommand(itemRoot(item), arguments, {}, [this, key = itemKey(item), title, pathLabel, comparison](const QByteArray &output) {
            openDiffTab(key, title, pathLabel, comparison, output);
        }, false, group == Group::Untracked);
    }

    void openDiffTab(const QByteArray &key, const QString &title, const QString &path, const QString &comparison, const QByteArray &output)
    {
        auto *tab = m_diffTabs.value(key).data();
        if (tab) {
            tab->setDiff(output);
        } else {
            auto widget = std::make_unique<DiffWidget>(title, path, comparison);
            widget->setDiff(output);
            if (!m_window->addWidget(widget.get())) {
                showError(i18n("Kate could not open the diff tab."));
                return;
            }
            tab = widget.release();
            m_diffTabs.insert(key, tab);
        }
        m_window->activateWidget(tab);
        tab->setFocus();
    }

    void showError(const QString &error)
    {
        auto *message = new QMessageBox(QMessageBox::Warning, pluginName(), error, QMessageBox::Ok, m_panel);
        message->setTextFormat(Qt::PlainText);
        message->setAttribute(Qt::WA_DeleteOnClose);
        message->open();
    }

    void runCommand(const QString &root, const QStringList &arguments, const QByteArray &input,
                    const std::function<void(const QByteArray &)> &success, bool changesStatus, bool diffExitCode = false,
                    const std::function<void(const QString &)> &failure = {})
    {
        if (m_command) {
            return;
        }
        auto *process = new QProcess(this);
        m_command = process;
        m_commandChangesStatus = changesStatus;
        process->setWorkingDirectory(root);
        connect(process, &QProcess::started, this, [process, input] {
            process->write(input);
            process->closeWriteChannel();
        });
        const auto reportFailure = [this, failure](const QString &error) {
            if (failure) {
                failure(error);
            } else {
                showError(error);
            }
        };
        connect(process, &QProcess::errorOccurred, this, [this, process, reportFailure](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                reportFailure(process->errorString());
                commandDone(process);
            }
        });
        connect(process, &QProcess::finished, this, [this, process, success, diffExitCode, reportFailure](int code, QProcess::ExitStatus status) {
            const QByteArray output = process->readAllStandardOutput();
            if (status == QProcess::NormalExit && (code == 0 || (code == 1 && diffExitCode && !output.isEmpty()))) {
                if (success) {
                    success(output);
                }
            } else {
                const QString error = QString::fromUtf8(process->readAllStandardError()).trimmed();
                reportFailure(error.isEmpty() ? i18n("Git exited with code %1.", code) : error);
            }
            commandDone(process);
        });
        updateActions();
        m_status->setText(i18n("Running Git in %1…", root));
        process->start(QStringLiteral("git"), gitArguments(arguments));
    }

    void commandDone(QProcess *process)
    {
        m_command = nullptr;
        process->deleteLater();
        if (m_commandChangesStatus) {
            ++m_folderRevision;
            m_refreshAfterCommand = true;
        }
        updateStatus();
        updateActions();
        refresh(false);
    }

    KTextEditor::MainWindow *const m_window;
    QWidget *const m_panel;
    QHash<QByteArray, QPointer<DiffWidget>> m_diffTabs;
    QHash<QByteArray, QPointer<HistoryWidget>> m_historyTabs;
    QPointer<CommitDialog> m_commitDialog;
    QStackedWidget *m_pages = nullptr;
    QTreeWidget *m_tree = nullptr;
    FolderList *m_folderList = nullptr;
    QLabel *m_status = nullptr;
    QAction *m_stage = nullptr;
    QAction *m_unstage = nullptr;
    QAction *m_commit = nullptr;
    QAction *m_history = nullptr;
    QAction *m_refresh = nullptr;
    QAction *m_currentFileHistory = nullptr;
    QProcess *m_command = nullptr;
    bool m_commandChangesStatus = false;
    bool m_refreshAfterCommand = false;
    QTimer m_poll;
    QFutureWatcher<Snapshot> m_scan;
    bool m_scanning = false;
    bool m_discoverPending = false;
    bool m_rememberFolder = false;
    int m_scanRevision = 0;
    int m_folderRevision = 0;
    QString m_folder;
    QString m_snapshotError;
    QList<Repository> m_repositories;
};

class GitGraciousPlugin final : public KTextEditor::Plugin
{
    Q_OBJECT

public:
    using KTextEditor::Plugin::Plugin;

    QObject *createView(KTextEditor::MainWindow *window) override
    {
        return new GitGraciousView(this, window);
    }
};
}

K_PLUGIN_CLASS_WITH_JSON(GitGraciousPlugin, "gitgracious.json")

#include "gitgracious.moc"
