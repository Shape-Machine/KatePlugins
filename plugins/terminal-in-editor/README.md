# Shape Machine Terminal in Editor

Follow the [build and install instructions](../../README.md#build-and-install) and enable **Shape Machine Terminal in Editor** under **Settings → Configure Kate → Plugins**. The plugin uses the Konsole component from the `konsole` package.

Choose **Tools → New Editor Terminal Tab** to open and focus a shell alongside your files in the active split. Each new shell starts in the current local folder of Kate's **Filesystem** panel, even when the panel is hidden. Enable Kate's **File System Browser** plugin to use this feature. If the panel has no usable local folder, the shell starts in the active local file's directory, or in your home directory if there is no active local file.

Terminal tabs show the terminal icon at an idle prompt and add the foreground process name while a command runs. With a terminal tab active, choose **Rename Terminal Tab…** from Tools or the command palette to set a custom title. Leave the title blank to resume automatic titles.

Assign a shortcut to **New Editor Terminal Tab** in **Settings → Configure Keyboard Shortcuts**. Kate's **Next Tab** and **Previous Tab** shortcuts also work while the terminal has focus. Close a terminal tab with its close button or type `exit` at the shell prompt. Disabling the plugin closes its terminal tabs.
