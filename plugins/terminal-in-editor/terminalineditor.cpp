// SPDX-License-Identifier: GPL-2.0-or-later

#include <KActionCollection>
#include <KLocalizedString>
#include <KParts/ReadOnlyPart>
#include <KPluginFactory>
#include <KTextEditor/Document>
#include <KTextEditor/MainWindow>
#include <KTextEditor/Plugin>
#include <KTextEditor/View>
#include <KXMLGUIClient>
#include <KXMLGUIFactory>
#include <KXmlGuiWindow>
#include <kde_terminal_interface.h>

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QList>
#include <QMessageBox>
#include <QPointer>
#include <QUrl>
#include <QVariant>
#include <QVBoxLayout>
#include <QWidget>

#include <memory>
#include <utility>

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
    QString startingDirectory() const
    {
        if (const auto *projectView = m_mainWindow->pluginView(QStringLiteral("kateprojectplugin"))) {
            const QString projectDirectory = projectView->property("projectBaseDir").toString();
            if (!projectDirectory.isEmpty() && QFileInfo(projectDirectory).isDir()) {
                return projectDirectory;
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
        auto tab = std::make_unique<QWidget>();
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

        auto *layout = new QVBoxLayout(tab.get());
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(part->widget());
        tab->setFocusProxy(part->widget());
        tab->setWindowTitle(i18n("Terminal %1", m_nextTerminal));
        tab->setWindowIcon(QIcon::fromTheme(QStringLiteral("utilities-terminal")));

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
        ++m_nextTerminal;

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
    }

    KTextEditor::MainWindow *const m_mainWindow;
    QList<QPointer<QWidget>> m_terminalTabs;
    int m_nextTerminal = 1;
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
