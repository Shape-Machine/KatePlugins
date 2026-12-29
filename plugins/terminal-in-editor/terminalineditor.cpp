// SPDX-License-Identifier: GPL-2.0-or-later

#include <KActionCollection>
#include <KConfig>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KParts/ReadOnlyPart>
#include <KPluginFactory>
#include <KTextEditor/Document>
#include <KTextEditor/MainWindow>
#include <KTextEditor/Plugin>
#include <KTextEditor/SessionConfigInterface>
#include <KTextEditor/View>
#include <KXMLGUIClient>
#include <KXMLGUIFactory>
#include <KXmlGuiWindow>
#include <kde_terminal_interface.h>

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QList>
#include <QMessageBox>
#include <QPointer>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <memory>
#include <utility>

class TerminalTab final : public QWidget
{
    Q_OBJECT

public:
    void setTerminalPart(KParts::ReadOnlyPart *part)
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(part->widget());
        setFocusProxy(part->widget());
        setWindowIcon(QIcon::fromTheme(QStringLiteral("utilities-terminal")));

        m_part = part;
        m_titleTimer.setInterval(500);
        connect(&m_titleTimer, &QTimer::timeout, this, &TerminalTab::updateAutomaticTitle);
        connect(part, &QObject::destroyed, &m_titleTimer, &QTimer::stop);
        m_titleTimer.start();
    }

    void setCustomTitle(const QString &title)
    {
        const QString customTitle = title.trimmed();
        if (customTitle.isEmpty()) {
            updateAutomaticTitle();
            if (m_part) {
                m_titleTimer.start();
            }
        } else {
            m_titleTimer.stop();
            setWindowTitle(customTitle);
        }
    }

private:
    void updateAutomaticTitle()
    {
        if (!m_part) {
            return;
        }
        // The last Konsole session can disappear before its KPart is deleted.
        if (const auto *tabs = qobject_cast<QTabWidget *>(m_part->widget()); tabs && tabs->count() == 0) {
            return;
        }
        const auto title = qobject_cast<TerminalInterface *>(m_part.data())->foregroundProcessName().simplified();
        if (title != windowTitle()) {
            setWindowTitle(title);
        }
    }

    QPointer<KParts::ReadOnlyPart> m_part;
    QTimer m_titleTimer;
};

class TerminalInEditorView final : public QObject, public KXMLGUIClient
{
    Q_OBJECT

public:
    explicit TerminalInEditorView(KTextEditor::MainWindow *mainWindow)
        : m_mainWindow(mainWindow)
    {
        setComponentName(QStringLiteral("kateplugins_editor_tabs"), i18n("Shape Machine Terminal in Editor"));
        auto *action = actionCollection()->addAction(QStringLiteral("kateplugins_editor_tabs_new_terminal"));
        action->setText(i18n("New Editor Terminal Tab"));
        action->setIcon(QIcon::fromTheme(QStringLiteral("utilities-terminal")));
        connect(action, &QAction::triggered, this, &TerminalInEditorView::openTerminal);

        m_renameAction = actionCollection()->addAction(QStringLiteral("kateplugins_editor_tabs_rename_terminal"));
        m_renameAction->setText(i18n("Rename Terminal Tab…"));
        m_renameAction->setEnabled(false);
        connect(m_renameAction, &QAction::triggered, this, &TerminalInEditorView::renameTerminal);
        connect(m_mainWindow, &KTextEditor::MainWindow::viewChanged, this, &TerminalInEditorView::updateRenameAction);
        connect(m_mainWindow, &KTextEditor::MainWindow::widgetRemoved, this, &TerminalInEditorView::updateRenameAction, Qt::QueuedConnection);

        setXMLFile(QStringLiteral(":/kateplugins/terminal-in-editor/terminalineditorui.rc"));
        m_mainWindow->guiFactory()->addClient(this);
    }

    ~TerminalInEditorView() override
    {
        if (factory()) {
            factory()->removeClient(this);
        }
        for (const auto &tab : std::as_const(m_terminalTabs)) {
            if (tab) {
                m_mainWindow->removeWidget(tab);
            }
        }
    }

private Q_SLOTS:
    void allowKateTabShortcut(QKeyEvent *event, bool &overrideShortcut)
    {
        const auto *window = qobject_cast<KXmlGuiWindow *>(m_mainWindow->window());
        if (!window) {
            return;
        }

        const QKeySequence keySequence(event->keyCombination());
        for (const char *name : {"view_next_tab", "view_prev_tab"}) {
            const auto *action = window->actionCollection()->action(QLatin1String(name));
            if (action && action->isEnabled() && action->shortcuts().contains(keySequence)) {
                overrideShortcut = false;
                return;
            }
        }
    }

private:
    void updateRenameAction()
    {
        m_renameAction->setEnabled(qobject_cast<TerminalTab *>(m_mainWindow->activeWidget()));
    }

    void renameTerminal()
    {
        const QPointer<TerminalTab> tab(qobject_cast<TerminalTab *>(m_mainWindow->activeWidget()));
        if (!tab) {
            return;
        }

        bool accepted = false;
        const QString title = QInputDialog::getText(m_mainWindow->window(),
                                                    i18n("Rename Terminal Tab"),
                                                    i18n("Title (leave blank for automatic titles)"),
                                                    QLineEdit::Normal,
                                                    tab->windowTitle(),
                                                    &accepted);
        if (accepted && tab) {
            tab->setCustomTitle(title);
        }
    }

    QString startingDirectory() const
    {
        auto *browserView = m_mainWindow->pluginView(QStringLiteral("katefilebrowserplugin"));
        if (auto *session = qobject_cast<KTextEditor::SessionConfigInterface *>(browserView)) {
            // Snapshot the live browser location without writing to Kate's session file.
            KConfig config(QString(), KConfig::SimpleConfig);
            auto group = config.group(QStringLiteral("Filesystem"));
            session->writeSessionConfig(group);
            const QUrl url = group.readEntry("location", QUrl());
            if (url.isLocalFile()) {
                const QString directory = url.toLocalFile();
                if (QFileInfo(directory).isDir()) {
                    return directory;
                }
            }
        }

        if (const auto *view = m_mainWindow->activeView()) {
            const QUrl url = view->document()->url();
            if (url.isLocalFile()) {
                return QFileInfo(url.toLocalFile()).absolutePath();
            }
        }
        return QDir::homePath();
    }

    void openTerminal()
    {
        const QString directory = startingDirectory();
        auto tab = std::make_unique<TerminalTab>();
        const KPluginMetaData metadata(QStringLiteral("kf6/parts/konsolepart"));
        const auto result = KPluginFactory::instantiatePlugin<KParts::ReadOnlyPart>(metadata, tab.get());
        auto *part = result.plugin;
        auto *terminal = qobject_cast<TerminalInterface *>(part);
        if (!terminal || !part->widget()) {
            QMessageBox::warning(m_mainWindow->window(),
                                 i18n("Shape Machine Terminal in Editor"),
                                 i18n("Could not load the Konsole component. Check that Konsole is installed."));
            return;
        }

        // Konsole exposes shortcut arbitration on the loaded KPart's meta-object.
        connect(part, SIGNAL(overrideShortcut(QKeyEvent*,bool&)), this, SLOT(allowKateTabShortcut(QKeyEvent*,bool&)));

        tab->setTerminalPart(part);

        if (!m_mainWindow->addWidget(tab.get())) {
            QMessageBox::warning(m_mainWindow->window(),
                                 i18n("Shape Machine Terminal in Editor"),
                                 i18n("Kate could not open the terminal tab."));
            return;
        }

        const QPointer<QWidget> terminalTab(tab.release());
        m_terminalTabs.removeIf([](const auto &item) {
            return item.isNull();
        });
        m_terminalTabs.append(terminalTab);

        // Konsole deletes the part after the shell exits. Let it finish before closing the Kate tab.
        connect(
            part,
            &QObject::destroyed,
            this,
            [this, terminalTab] {
                if (terminalTab) {
                    m_mainWindow->removeWidget(terminalTab);
                }
            },
            Qt::QueuedConnection);

        terminal->showShellInDir(directory);
        terminalTab->setFocus();
        updateRenameAction();
    }

    KTextEditor::MainWindow *const m_mainWindow;
    QList<QPointer<QWidget>> m_terminalTabs;
    QAction *m_renameAction;
};

class TerminalInEditorPlugin final : public KTextEditor::Plugin
{
    Q_OBJECT

public:
    using KTextEditor::Plugin::Plugin;

    QObject *createView(KTextEditor::MainWindow *mainWindow) override
    {
        return new TerminalInEditorView(mainWindow);
    }
};

K_PLUGIN_CLASS_WITH_JSON(TerminalInEditorPlugin, "terminalineditor.json")

#include "terminalineditor.moc"
