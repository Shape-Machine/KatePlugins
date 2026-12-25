// SPDX-License-Identifier: GPL-2.0-or-later

#include <KActionCollection>
#include <KLocalizedString>
#include <KPluginFactory>
#include <KTextEditor/MainWindow>
#include <KTextEditor/Plugin>
#include <KXMLGUIClient>
#include <KXMLGUIFactory>

#include <QAction>
#include <QMessageBox>

class HelloWorldView final : public QObject, public KXMLGUIClient
{
public:
    explicit HelloWorldView(KTextEditor::MainWindow *mainWindow)
    {
        auto *action = actionCollection()->addAction(QStringLiteral("kateplugins_hello_world_say_hello"));
        action->setText(i18n("Say Hello"));
        connect(action, &QAction::triggered, this, [mainWindow] {
            QMessageBox::information(mainWindow->window(), i18n("Shape Machine Hello World"), i18n("Hello, Kate!"));
        });

        setXMLFile(QStringLiteral(":/kateplugins/hello-world/helloworldui.rc"));
        mainWindow->guiFactory()->addClient(this);
    }

    ~HelloWorldView() override
    {
        if (factory()) {
            factory()->removeClient(this);
        }
    }
};

class HelloWorldPlugin final : public KTextEditor::Plugin
{
    Q_OBJECT

public:
    using KTextEditor::Plugin::Plugin;

    QObject *createView(KTextEditor::MainWindow *mainWindow) override
    {
        return new HelloWorldView(mainWindow);
    }
};

K_PLUGIN_CLASS_WITH_JSON(HelloWorldPlugin, "helloworld.json")

#include "helloworld.moc"
