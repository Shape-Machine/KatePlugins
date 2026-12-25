# Shape Machine Terminal in Editor

Follow the [build and install instructions](../../README.md#build-and-install) and enable **Shape Machine Terminal in Editor** under **Settings → Configure Kate → Plugins**. The plugin uses the Konsole component from the `konsole` package.

Choose **Tools → New Editor Terminal Tab** to open and focus a shell alongside your files in the active split. Each tab has its own shell session. It starts in the active local file's directory, or in your home directory if there is no active local file.

Assign a shortcut to **New Editor Terminal Tab** in **Settings → Configure Keyboard Shortcuts**. Close a terminal tab with its close button or type `exit` at the shell prompt. Disabling the plugin closes its terminal tabs.
