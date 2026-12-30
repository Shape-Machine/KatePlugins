// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace GitGracious
{
class HistoryWidget final : public QWidget
{
public:
    using OpenPatch = std::function<void(const QByteArray &key, const QString &title, const QString &path,
                                         const QString &comparison, const QByteArray &patch)>;

    HistoryWidget(const QString &root, const QString &path, OpenPatch openPatch);
    ~HistoryWidget() override;

    void refresh();

private:
    void selectBranch();
    void loadCommits();
    QListWidgetItem *selectedCommit() const;
    void selectCommit();
    void showPatch(QTreeWidgetItem *item);
    void updateControls();
    void runGit(const QStringList &arguments, std::function<void(const QByteArray &)> success, bool allowMissingHead = false);

    const QString m_root;
    const QString m_path;
    const OpenPatch m_openPatch;
    QString m_historyPath;
    QString m_tip;
    QString m_detailObject;
    QComboBox *m_branches;
    QListWidget *m_commits;
    QWidget *m_details;
    QTreeWidget *m_files;
    QPlainTextEdit *m_message;
    QLabel *m_status;
    QPushButton *m_refresh;
    QPushButton *m_more;
    QPushButton *m_showPatch;
    QProcess *m_process = nullptr;
    bool m_hasMore = false;
};
}
